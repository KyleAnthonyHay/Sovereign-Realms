// Internet play through Epic Online Services (VLOnline.h; Docs/Multiplayer/ONLINE.md).

#include "VLOnline.h"
#include "SovereignRealms.h"
#include "VLHUD.h"
#include "VLMaps.h"
#include "VLNet.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

#if WITH_EOS_SDK
#include "IEOSSDKManager.h"
#include "SocketSubsystemEOS.h"
#include "SocketSubsystemEOSUtils.h"
#include "eos_sdk.h"
#include "eos_connect.h"
#include "eos_lobby.h"
#endif

// The product's keys (Epic's developer portal > Sovereign Realms > Product Settings): a local file, not in git.
#if __has_include("VLOnlineKeys.h")
#include "VLOnlineKeys.h"
#define VL_HAS_EOS_KEYS (WITH_EOS_SDK)
#else
#define VL_HAS_EOS_KEYS 0
#endif

namespace
{
	// letters and digits nobody misreads for one another (no 0 / O, 1 / I / L)
	constexpr const TCHAR* CodeChars = TEXT("ABCDEFGHJKMNPQRSTUVWXYZ23456789");
	// the lobby's id is this and the code: the code alone is what players type
	FString LobbyIdFor(const FString& Code) { return FString(TEXT("SovereignRealms-")) + Code; }
}

#if WITH_EOS_SDK
// --------------------------------------------------------------------------------------------- EOS plumbing

struct FVLOnlineState
{
	IEOSPlatformHandlePtr Platform;
	EOS_ProductUserId User = nullptr;
	TSharedPtr<FSocketSubsystemEOS, ESPMode::ThreadSafe> Sockets;
	FString LobbyId;
	EOS_NotificationId AuthExpiry = EOS_INVALID_NOTIFICATIONID;
	bool bSigningIn = false;
	TArray<TFunction<void(bool, const FString&)>> Waiting;
};

namespace
{
	FString ResultText(EOS_EResult Result) { return UTF8_TO_TCHAR(EOS_EResult_ToString(Result)); }

	/** An EOS completion callback as a TFunction: ClientData owns it, deleted once the operation is complete. */
	template <typename TInfo>
	struct TVLCall
	{
		TFunction<void(const TInfo&)> Fn;
		static void EOS_CALL Done(const TInfo* Data)
		{
			TVLCall* Self = static_cast<TVLCall*>(Data->ClientData);
			if (!EOS_EResult_IsOperationComplete(Data->ResultCode))
			{
				return;
			}
			Self->Fn(*Data);
			delete Self;
		}
		static void* Make(TFunction<void(const TInfo&)> InFn) { return new TVLCall{ MoveTemp(InFn) }; }
	};

	/** What the EOS sockets ask of the game: who is signed in. (One game, one player: no per-world instances.) */
	class FVLSocketUtils : public ISocketSubsystemEOSUtils
	{
	public:
		explicit FVLSocketUtils(const TSharedPtr<FVLOnlineState>& InState) : State(InState) {}
		virtual EOS_ProductUserId GetLocalUserId() override
		{
			const TSharedPtr<FVLOnlineState> S = State.Pin();
			return S ? S->User : nullptr;
		}
		virtual FString GetSessionId() override
		{
			const TSharedPtr<FVLOnlineState> S = State.Pin();
			return S ? S->LobbyId : FString();
		}
		virtual FName GetSubsystemInstanceName() override { return NAME_None; }
		virtual bool IsLoggedIn() override { return GetLocalUserId() != nullptr; }

	private:
		TWeakPtr<FVLOnlineState> State;
	};

	FString UserText(EOS_ProductUserId User)
	{
		char Buffer[EOS_PRODUCTUSERID_MAX_LENGTH + 1] = {};
		int32_t Length = sizeof(Buffer);
		return User && EOS_ProductUserId_ToString(User, Buffer, &Length) == EOS_EResult::EOS_Success ? FString(UTF8_TO_TCHAR(Buffer)) : FString();
	}

	/** Device-id sign-in, step by step (makes the device id the first time, the EOS user the first time too). */
	void LoginDevice(EOS_HConnect Connect, TFunction<void(EOS_EResult, EOS_ProductUserId)> Done)
	{
		EOS_Connect_Credentials Credentials = {};
		Credentials.ApiVersion = EOS_CONNECT_CREDENTIALS_API_LATEST;
		Credentials.Type = EOS_EExternalCredentialType::EOS_ECT_DEVICEID_ACCESS_TOKEN;
		Credentials.Token = nullptr;
		EOS_Connect_UserLoginInfo Info = {};
		Info.ApiVersion = EOS_CONNECT_USERLOGININFO_API_LATEST;
		Info.DisplayName = "Player";
		EOS_Connect_LoginOptions Options = {};
		Options.ApiVersion = EOS_CONNECT_LOGIN_API_LATEST;
		Options.Credentials = &Credentials;
		Options.UserLoginInfo = &Info;
		EOS_Connect_Login(Connect, &Options, TVLCall<EOS_Connect_LoginCallbackInfo>::Make([Connect, Done](const EOS_Connect_LoginCallbackInfo& Data)
		{
			if (Data.ResultCode == EOS_EResult::EOS_InvalidUser && Data.ContinuanceToken)
			{
				// the first time this device signs in to this product: an EOS user is made for it
				EOS_Connect_CreateUserOptions Create = {};
				Create.ApiVersion = EOS_CONNECT_CREATEUSER_API_LATEST;
				Create.ContinuanceToken = Data.ContinuanceToken;
				EOS_Connect_CreateUser(Connect, &Create, TVLCall<EOS_Connect_CreateUserCallbackInfo>::Make([Done](const EOS_Connect_CreateUserCallbackInfo& Made)
				{
					Done(Made.ResultCode, Made.LocalUserId);
				}), &TVLCall<EOS_Connect_CreateUserCallbackInfo>::Done);
				return;
			}
			Done(Data.ResultCode, Data.LocalUserId);
		}), &TVLCall<EOS_Connect_LoginCallbackInfo>::Done);
	}
}
#else
struct FVLOnlineState {};
#endif

// --------------------------------------------------------------------------------------------- the subsystem

UVLOnline* UVLOnline::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
	return Instance ? Instance->GetSubsystem<UVLOnline>() : nullptr;
}

bool UVLOnline::IsConfigured()
{
	return VL_HAS_EOS_KEYS != 0;
}

FString UVLOnline::CleanCode(const FString& Typed)
{
	FString Out;
	for (const TCHAR C : Typed)
	{
		if (FChar::IsAlnum(C))
		{
			Out.AppendChar(FChar::ToUpper(C));
		}
	}
	return Out.Len() == CodeLength ? Out : FString();
}

void UVLOnline::Deinitialize()
{
	CloseLobby();
#if WITH_EOS_SDK
	if (State.IsValid())
	{
		if (State->Platform && State->AuthExpiry != EOS_INVALID_NOTIFICATIONID)
		{
			EOS_Connect_RemoveNotifyAuthExpiration(EOS_Platform_GetConnectInterface(*State->Platform), State->AuthExpiry);
		}
		if (State->Sockets)
		{
			State->Sockets->Shutdown();
			State->Sockets.Reset();
		}
		State->User = nullptr;
		State->Platform.Reset();
	}
#endif
	State.Reset();
	Super::Deinitialize();
}

bool UVLOnline::IsBusy() const
{
	return Step != EStep::Idle;
}

FString UVLOnline::Status() const
{
	switch (Step)
	{
	case EStep::SigningIn: return TEXT("Connecting to Epic Online Services ...");
	case EStep::OpeningLobby: return TEXT("Opening the match ...");
	case EStep::Finding: return FString::Printf(TEXT("Looking for the match %s ..."), *Code);
	default: return FString();
	}
}

bool UVLOnline::IsSignedIn() const
{
#if WITH_EOS_SDK
	return State.IsValid() && State->User != nullptr && State->Sockets.IsValid();
#else
	return false;
#endif
}

void UVLOnline::Fail(const FString& Why)
{
	Step = EStep::Idle;
	Error = Why;
	MatchCode.Reset();          // (no match came of it)
	UE_LOG(LogSovereignRealms, Warning, TEXT("online: %s"), *Why);
}

void UVLOnline::Cancel()
{
	if (Step != EStep::Idle)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("online: cancelled"));
	}
	++Request;
	Step = EStep::Idle;
	CloseLobby();
}

bool UVLOnline::EnsurePlatform(FString& Why)
{
#if VL_HAS_EOS_KEYS
	if (!State.IsValid())
	{
		State = MakeShared<FVLOnlineState>();
	}
	if (State->Platform)
	{
		return true;
	}
	IEOSSDKManager* Manager = IEOSSDKManager::Get();
	if (!Manager || !Manager->IsInitialized())
	{
		Why = TEXT("Epic Online Services did not start on this computer (see the log)");
		return false;
	}
	static const FString ConfigName = TEXT("SovereignRealms");
	if (!Manager->GetPlatformConfig(ConfigName))
	{
		FEOSSDKPlatformConfig Config;
		Config.Name = ConfigName;
		Config.ProductId = TEXT(VL_EOS_PRODUCT_ID);
		Config.SandboxId = TEXT(VL_EOS_SANDBOX_ID);
		Config.DeploymentId = TEXT(VL_EOS_DEPLOYMENT_ID);
		Config.ClientId = TEXT(VL_EOS_CLIENT_ID);
		Config.ClientSecret = TEXT(VL_EOS_CLIENT_SECRET);
		const FString CacheBase = Manager->GetCacheDirBase();
		Config.CacheDirectory = CacheBase.IsEmpty() ? FString() : CacheBase / TEXT("SovereignRealms");
		Config.bIsServer = false;
		Config.bLoadingInEditor = !IsRunningGame();
		Config.bDisableOverlay = true;          // (no Epic overlay: there is no Epic account to show)
		Config.bDisableSocialOverlay = true;
		Config.bEnableRTC = false;              // (no voice)
		Manager->AddPlatformConfig(Config);
	}
	State->Platform = Manager->CreatePlatform(ConfigName);
	if (!State->Platform)
	{
		Why = TEXT("Epic Online Services refused this build's keys (see the log)");
		return false;
	}
	return true;
#else
	Why = TEXT("Online play is not set up in this build (no Epic Online Services keys)");
	return false;
#endif
}

void UVLOnline::SignIn(TFunction<void(bool bOk, const FString& Why)> Done)
{
#if VL_HAS_EOS_KEYS
	FString Why;
	if (!EnsurePlatform(Why))
	{
		Done(false, Why);
		return;
	}
	if (IsSignedIn())
	{
		Done(true, FString());
		return;
	}
	State->Waiting.Add(MoveTemp(Done));
	if (State->bSigningIn)
	{
		return;
	}
	State->bSigningIn = true;
	const TWeakPtr<FVLOnlineState> Weak = State;
	auto Finish = [Weak](bool bOk, const FString& Message)
	{
		const TSharedPtr<FVLOnlineState> S = Weak.Pin();
		if (!S)
		{
			return;
		}
		S->bSigningIn = false;
		TArray<TFunction<void(bool, const FString&)>> Calls = MoveTemp(S->Waiting);
		for (TFunction<void(bool, const FString&)>& Call : Calls)
		{
			Call(bOk, Message);
		}
	};
	const EOS_HConnect Connect = EOS_Platform_GetConnectInterface(*State->Platform);
	EOS_Connect_CreateDeviceIdOptions DeviceOptions = {};
	DeviceOptions.ApiVersion = EOS_CONNECT_CREATEDEVICEID_API_LATEST;
	DeviceOptions.DeviceModel = PLATFORM_MAC ? "Mac" : "PC";
	EOS_Connect_CreateDeviceId(Connect, &DeviceOptions, TVLCall<EOS_Connect_CreateDeviceIdCallbackInfo>::Make([Weak, Connect, Finish](const EOS_Connect_CreateDeviceIdCallbackInfo& Device)
	{
		// (made now, or made on an earlier day: either way there is one)
		if (Device.ResultCode != EOS_EResult::EOS_Success && Device.ResultCode != EOS_EResult::EOS_DuplicateNotAllowed)
		{
			Finish(false, FString::Printf(TEXT("Could not sign in to Epic Online Services (device id: %s)"), *ResultText(Device.ResultCode)));
			return;
		}
		LoginDevice(Connect, [Weak, Connect, Finish](EOS_EResult Result, EOS_ProductUserId User)
		{
			const TSharedPtr<FVLOnlineState> S = Weak.Pin();
			if (!S)
			{
				return;
			}
			if (Result != EOS_EResult::EOS_Success || !User)
			{
				Finish(false, Result == EOS_EResult::EOS_NoConnection || Result == EOS_EResult::EOS_TimedOut
					? FString(TEXT("Could not reach Epic Online Services: is this computer on the internet?"))
					: FString::Printf(TEXT("Could not sign in to Epic Online Services (%s)"), *ResultText(Result)));
				return;
			}
			S->User = User;
			UE_LOG(LogSovereignRealms, Log, TEXT("online: signed in to Epic Online Services as %s"), *UserText(User));
			if (!S->Sockets)
			{
				S->Sockets = MakeShared<FSocketSubsystemEOS, ESPMode::ThreadSafe>(S->Platform, MakeShared<FVLSocketUtils, ESPMode::ThreadSafe>(S));
				FString SocketError;
				if (!S->Sockets->Init(SocketError))
				{
					S->Sockets.Reset();
					Finish(false, FString::Printf(TEXT("Could not start online connections (%s)"), *SocketError));
					return;
				}
			}
			if (S->AuthExpiry == EOS_INVALID_NOTIFICATIONID)
			{
				// the sign-in lasts about an hour: it is renewed with the same device id (the same user) before then
				EOS_Connect_AddNotifyAuthExpirationOptions Notify = {};
				Notify.ApiVersion = EOS_CONNECT_ADDNOTIFYAUTHEXPIRATION_API_LATEST;
				struct FRenew
				{
					static void EOS_CALL Call(const EOS_Connect_AuthExpirationCallbackInfo* Data)
					{
						// (ClientData: the state, which removes this notification before it goes: UVLOnline::Deinitialize)
						const FVLOnlineState* S = static_cast<const FVLOnlineState*>(Data->ClientData);
						if (S && S->Platform)
						{
							LoginDevice(EOS_Platform_GetConnectInterface(*S->Platform), [](EOS_EResult R, EOS_ProductUserId)
							{
								UE_LOG(LogSovereignRealms, Log, TEXT("online: sign-in renewed (%s)"), *ResultText(R));
							});
						}
					}
				};
				S->AuthExpiry = EOS_Connect_AddNotifyAuthExpiration(Connect, &Notify, S.Get(), &FRenew::Call);
			}
			Finish(true, FString());
		});
	}), &TVLCall<EOS_Connect_CreateDeviceIdCallbackInfo>::Done);
#else
	Done(false, TEXT("Online play is not set up in this build (no Epic Online Services keys)"));
#endif
}

void UVLOnline::Host(const UObject* WorldContext, int32 Map)
{
	Cancel();
	Error.Reset();
	Code.Reset();
	MatchCode.Reset();
	Context = const_cast<UObject*>(WorldContext);
	if (!IsConfigured())
	{
		Fail(TEXT("Online play is not set up in this build (no Epic Online Services keys)"));
		return;
	}
	Step = EStep::SigningIn;
	const int32 Mine = Request;
	TWeakObjectPtr<UVLOnline> WeakThis(this);
	UE_LOG(LogSovereignRealms, Log, TEXT("online: hosting %s: signing in"), AVLHUD::MapName(Map));
	SignIn([WeakThis, Mine, Map](bool bOk, const FString& Why)
	{
		UVLOnline* Self = WeakThis.Get();
		if (!Self || Mine != Self->Request)
		{
			return;
		}
		if (!bOk)
		{
			Self->Fail(Why);
			return;
		}
		Self->OpenLobby(Map, 0);
	});
}

void UVLOnline::OpenLobby(int32 Map, int32 Attempt)
{
#if VL_HAS_EOS_KEYS
	Step = EStep::OpeningLobby;
	// (from a new GUID, not FMath::Rand: the engine's generator starts the same in every game, and so would the codes)
	FString NewCode;
	const uint32 Count = FCString::Strlen(CodeChars);
	const FGuid Guid = FGuid::NewGuid();
	uint64 Bits = (uint64(Guid.A) << 32 | Guid.B) ^ (uint64(Guid.C) << 32 | Guid.D);
	for (int32 i = 0; i < CodeLength; ++i)
	{
		NewCode.AppendChar(CodeChars[Bits % Count]);
		Bits /= Count;
	}
	const FTCHARToUTF8 Id(*LobbyIdFor(NewCode));
	EOS_Lobby_CreateLobbyOptions Options = {};
	Options.ApiVersion = EOS_LOBBY_CREATELOBBY_API_LATEST;
	Options.LocalUserId = State->User;
	Options.MaxLobbyMembers = 2;
	Options.PermissionLevel = EOS_ELobbyPermissionLevel::EOS_LPL_PUBLICADVERTISED;     // (found by its id: the code)
	Options.bPresenceEnabled = EOS_FALSE;
	Options.bAllowInvites = EOS_FALSE;
	Options.BucketId = "SovereignRealms";
	Options.bDisableHostMigration = EOS_TRUE;
	Options.bEnableRTCRoom = EOS_FALSE;
	Options.LobbyId = Id.Get();
	Options.bEnableJoinById = EOS_FALSE;
	const int32 Mine = Request;
	TWeakObjectPtr<UVLOnline> WeakThis(this);
	EOS_Lobby_CreateLobby(EOS_Platform_GetLobbyInterface(*State->Platform), &Options, TVLCall<EOS_Lobby_CreateLobbyCallbackInfo>::Make(
		[WeakThis, Mine, Map, Attempt, NewCode](const EOS_Lobby_CreateLobbyCallbackInfo& Data)
	{
		UVLOnline* Self = WeakThis.Get();
		if (!Self)
		{
			return;
		}
		if (Mine != Self->Request)
		{
			// (cancelled meanwhile: the lobby that was made goes again)
			if (Data.ResultCode == EOS_EResult::EOS_Success && Data.LobbyId && Self->State.IsValid())
			{
				Self->State->LobbyId = UTF8_TO_TCHAR(Data.LobbyId);
				Self->CloseLobby();
			}
			return;
		}
		if (Data.ResultCode != EOS_EResult::EOS_Success)
		{
			if (Attempt < 3 && Data.ResultCode != EOS_EResult::EOS_NoConnection && Data.ResultCode != EOS_EResult::EOS_InvalidAuth)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("online: the code %s could not be used (%s): another"), *NewCode, *ResultText(Data.ResultCode));
				Self->OpenLobby(Map, Attempt + 1);
				return;
			}
			Self->Fail(FString::Printf(TEXT("Could not open the online match (%s)"), *ResultText(Data.ResultCode)));
			return;
		}
		Self->State->LobbyId = Data.LobbyId ? FString(UTF8_TO_TCHAR(Data.LobbyId)) : LobbyIdFor(NewCode);
		Self->Code = NewCode;
		Self->MatchCode = NewCode;
		Self->Step = EStep::Idle;
		UE_LOG(LogSovereignRealms, Log, TEXT("online: the match is open: code %s (lobby %s)"), *NewCode, *Self->State->LobbyId);
		Self->AdvertiseMap(Map);
		if (UVLNetSession* Session = UVLNetSession::Get(Self->Context.Get()))
		{
			Session->Host(Self->Context.Get(), Map, true);
		}
	}), &TVLCall<EOS_Lobby_CreateLobbyCallbackInfo>::Done);
#endif
}

void UVLOnline::Join(const UObject* WorldContext, const FString& Typed)
{
	Cancel();
	Error.Reset();
	Code = CleanCode(Typed);
	MatchCode = Code;           // (kept for the match: the pause menu shows it)
	JoinMap = INDEX_NONE;
	Context = const_cast<UObject*>(WorldContext);
	if (Code.IsEmpty())
	{
		Fail(FString::Printf(TEXT("A match code is %d letters and digits, like K7QM2X"), CodeLength));
		return;
	}
	if (!IsConfigured())
	{
		Fail(TEXT("Online play is not set up in this build (no Epic Online Services keys)"));
		return;
	}
	Step = EStep::SigningIn;
	const int32 Mine = Request;
	TWeakObjectPtr<UVLOnline> WeakThis(this);
	UE_LOG(LogSovereignRealms, Log, TEXT("online: joining the code %s: signing in"), *Code);
	SignIn([WeakThis, Mine](bool bOk, const FString& Why)
	{
		UVLOnline* Self = WeakThis.Get();
		if (!Self || Mine != Self->Request)
		{
			return;
		}
		if (!bOk)
		{
			Self->Fail(Why);
			return;
		}
#if VL_HAS_EOS_KEYS
		Self->Step = EStep::Finding;
		const EOS_HLobby Lobby = EOS_Platform_GetLobbyInterface(*Self->State->Platform);
		EOS_Lobby_CreateLobbySearchOptions SearchOptions = {};
		SearchOptions.ApiVersion = EOS_LOBBY_CREATELOBBYSEARCH_API_LATEST;
		SearchOptions.MaxResults = 1;
		EOS_HLobbySearch Search = nullptr;
		if (EOS_Lobby_CreateLobbySearch(Lobby, &SearchOptions, &Search) != EOS_EResult::EOS_Success || !Search)
		{
			Self->Fail(TEXT("Could not look for the match (see the log)"));
			return;
		}
		const FTCHARToUTF8 Id(*LobbyIdFor(Self->Code));
		EOS_LobbySearch_SetLobbyIdOptions ById = {};
		ById.ApiVersion = EOS_LOBBYSEARCH_SETLOBBYID_API_LATEST;
		ById.LobbyId = Id.Get();
		EOS_LobbySearch_SetLobbyId(Search, &ById);
		EOS_LobbySearch_FindOptions Find = {};
		Find.ApiVersion = EOS_LOBBYSEARCH_FIND_API_LATEST;
		Find.LocalUserId = Self->State->User;
		EOS_LobbySearch_Find(Search, &Find, TVLCall<EOS_LobbySearch_FindCallbackInfo>::Make([WeakThis, Mine, Search](const EOS_LobbySearch_FindCallbackInfo& Data)
		{
			EOS_ProductUserId Owner = nullptr;
			FString MapKey;
			if (Data.ResultCode == EOS_EResult::EOS_Success)
			{
				EOS_LobbySearch_GetSearchResultCountOptions CountOptions = {};
				CountOptions.ApiVersion = EOS_LOBBYSEARCH_GETSEARCHRESULTCOUNT_API_LATEST;
				if (EOS_LobbySearch_GetSearchResultCount(Search, &CountOptions) > 0)
				{
					EOS_LobbySearch_CopySearchResultByIndexOptions Copy = {};
					Copy.ApiVersion = EOS_LOBBYSEARCH_COPYSEARCHRESULTBYINDEX_API_LATEST;
					Copy.LobbyIndex = 0;
					EOS_HLobbyDetails Details = nullptr;
					if (EOS_LobbySearch_CopySearchResultByIndex(Search, &Copy, &Details) == EOS_EResult::EOS_Success && Details)
					{
						EOS_LobbyDetails_GetLobbyOwnerOptions OwnerOptions = {};
						OwnerOptions.ApiVersion = EOS_LOBBYDETAILS_GETLOBBYOWNER_API_LATEST;
						Owner = EOS_LobbyDetails_GetLobbyOwner(Details, &OwnerOptions);
						// (the host's map, advertised by AdvertiseMap: an older build's lobby has none)
						EOS_LobbyDetails_CopyAttributeByKeyOptions MapOptions = {};
						MapOptions.ApiVersion = EOS_LOBBYDETAILS_COPYATTRIBUTEBYKEY_API_LATEST;
						MapOptions.AttrKey = "MAP";
						EOS_Lobby_Attribute* Attribute = nullptr;
						if (EOS_LobbyDetails_CopyAttributeByKey(Details, &MapOptions, &Attribute) == EOS_EResult::EOS_Success && Attribute)
						{
							if (Attribute->Data && Attribute->Data->ValueType == EOS_EAttributeType::EOS_AT_STRING && Attribute->Data->Value.AsUtf8)
							{
								MapKey = UTF8_TO_TCHAR(Attribute->Data->Value.AsUtf8);
							}
							EOS_Lobby_Attribute_Release(Attribute);
						}
						EOS_LobbyDetails_Release(Details);
					}
				}
			}
			EOS_LobbySearch_Release(Search);
			UVLOnline* Self = WeakThis.Get();
			if (!Self || Mine != Self->Request)
			{
				return;
			}
			if (Data.ResultCode != EOS_EResult::EOS_Success && Data.ResultCode != EOS_EResult::EOS_NotFound)
			{
				Self->Fail(FString::Printf(TEXT("Could not look for the match (%s)"), *ResultText(Data.ResultCode)));
				return;
			}
			const FString Host = UserText(Owner);
			if (Host.IsEmpty())
			{
				if (UVLNetSession* Session = UVLNetSession::Get(Self->Context.Get()); Session && Session->GetRejoin().Equals(Self->Code, ESearchCase::IgnoreCase))
				{
					Session->ForgetRejoin();    // (the match left under way is over: its code is gone)
				}
				Self->Fail(FString::Printf(TEXT("No match has the code %s: check it with the host (their match must be open)"), *Self->Code));
				return;
			}
			if (Owner == Self->State->User)
			{
				Self->Fail(TEXT("That is this computer's own match: the other player types the code"));
				return;
			}
			Self->Step = EStep::Idle;
			Self->JoinMap = INDEX_NONE;
			for (int32 i = 0; !MapKey.IsEmpty() && i < VLMaps::Num(); ++i)
			{
				if (MapKey.Equals(VLMaps::Get(i).Key, ESearchCase::IgnoreCase) && VLMaps::Get(i).Kind != EVLMapKind::Test)
				{
					Self->JoinMap = i;
				}
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("online: the code %s is hosted by %s (map %s): connecting"), *Self->Code, *Host, MapKey.IsEmpty() ? TEXT("not advertised") : *MapKey);
			if (UVLNetSession* Session = UVLNetSession::Get(Self->Context.Get()))
			{
				// (the brackets keep the URL parser from reading "EOS" as a protocol: the host is all of "EOS:<id>")
				Session->Join(Self->Context.Get(), FString::Printf(TEXT("[EOS:%s]"), *Host), FString::Printf(TEXT("the match %s"), *Self->Code));
			}
		}), &TVLCall<EOS_LobbySearch_FindCallbackInfo>::Done);
#endif
	});
}

void UVLOnline::AdvertiseMap(int32 Map)
{
#if WITH_EOS_SDK
	// (2026-12-10) the lobby carries the map's key (public, as the lobby is found by its code): the joining game shows
	// that map's picture while it connects. Nothing waits on it: a lobby without it only shows no picture.
	if (!State.IsValid() || State->LobbyId.IsEmpty() || !State->Platform || !State->User || Map < 0 || Map >= VLMaps::Num())
	{
		return;
	}
	const EOS_HLobby Lobby = EOS_Platform_GetLobbyInterface(*State->Platform);
	const FTCHARToUTF8 Id(*State->LobbyId);
	EOS_Lobby_UpdateLobbyModificationOptions ModOptions = {};
	ModOptions.ApiVersion = EOS_LOBBY_UPDATELOBBYMODIFICATION_API_LATEST;
	ModOptions.LocalUserId = State->User;
	ModOptions.LobbyId = Id.Get();
	EOS_HLobbyModification Mod = nullptr;
	if (EOS_Lobby_UpdateLobbyModification(Lobby, &ModOptions, &Mod) != EOS_EResult::EOS_Success || !Mod)
	{
		UE_LOG(LogSovereignRealms, Warning, TEXT("online: the lobby's map could not be set (no modification handle)"));
		return;
	}
	const FString MapKey = VLMaps::Get(Map).Key;
	const FTCHARToUTF8 Key(*MapKey);
	EOS_Lobby_AttributeData Data = {};
	Data.ApiVersion = EOS_LOBBY_ATTRIBUTEDATA_API_LATEST;
	Data.Key = "MAP";
	Data.Value.AsUtf8 = Key.Get();
	Data.ValueType = EOS_EAttributeType::EOS_AT_STRING;
	EOS_LobbyModification_AddAttributeOptions Add = {};
	Add.ApiVersion = EOS_LOBBYMODIFICATION_ADDATTRIBUTE_API_LATEST;
	Add.Attribute = &Data;
	Add.Visibility = EOS_ELobbyAttributeVisibility::EOS_LAT_PUBLIC;
	if (EOS_LobbyModification_AddAttribute(Mod, &Add) == EOS_EResult::EOS_Success)
	{
		EOS_Lobby_UpdateLobbyOptions Update = {};
		Update.ApiVersion = EOS_LOBBY_UPDATELOBBY_API_LATEST;
		Update.LobbyModificationHandle = Mod;
		EOS_Lobby_UpdateLobby(Lobby, &Update, TVLCall<EOS_Lobby_UpdateLobbyCallbackInfo>::Make([MapKey](const EOS_Lobby_UpdateLobbyCallbackInfo& Info)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("online: the lobby advertises the map %s (%s)"), *MapKey, *ResultText(Info.ResultCode));
		}), &TVLCall<EOS_Lobby_UpdateLobbyCallbackInfo>::Done);
	}
	EOS_LobbyModification_Release(Mod);
#endif
}

void UVLOnline::CloseLobby()
{
#if WITH_EOS_SDK
	if (!State.IsValid() || State->LobbyId.IsEmpty() || !State->Platform || !State->User)
	{
		return;
	}
	const FTCHARToUTF8 Id(*State->LobbyId);
	EOS_Lobby_DestroyLobbyOptions Options = {};
	Options.ApiVersion = EOS_LOBBY_DESTROYLOBBY_API_LATEST;
	Options.LocalUserId = State->User;
	Options.LobbyId = Id.Get();
	const FString Closed = State->LobbyId;
	EOS_Lobby_DestroyLobby(EOS_Platform_GetLobbyInterface(*State->Platform), &Options, TVLCall<EOS_Lobby_DestroyLobbyCallbackInfo>::Make([Closed](const EOS_Lobby_DestroyLobbyCallbackInfo& Data)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("online: lobby %s closed (%s)"), *Closed, *ResultText(Data.ResultCode));
	}), &TVLCall<EOS_Lobby_DestroyLobbyCallbackInfo>::Done);
	State->LobbyId.Reset();
#endif
	Code.Reset();
}

// --------------------------------------------------------------------------------------------- console

namespace
{
	// vl.HostOnline <map> / vl.JoinCode <code>: the menu's online buttons, for scripts and the ~ console
	FAutoConsoleCommandWithWorldAndArgs CmdVLHostOnline(TEXT("vl.HostOnline"), TEXT("vl.HostOnline [realm|realmv2|realmv3|highlands]: host an internet match through Epic Online Services; the log and the banner show its code"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLOnline* Online = UVLOnline::Get(World))
			{
				Online->Host(World, AVLHUD::MapByName(Args.Num() > 0 ? Args[0] : FString(TEXT("realmv3"))));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdVLJoinCode(TEXT("vl.JoinCode"), TEXT("vl.JoinCode <code>: join the internet match with that code"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UVLOnline* Online = UVLOnline::Get(World); Online && Args.Num() > 0)
			{
				Online->Join(World, Args[0]);
			}
		}));
}
