using UnrealBuildTool;

public class SovereignRealms : ModuleRules
{
	public SovereignRealms(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicIncludePaths.Add(ModuleDirectory);
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "RenderCore", "RHI", "AIModule", "Slate", "SlateCore", "ApplicationCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Json", "MoviePlayer", "UMG" });      // the commander reads the map's json (VLAIWorld.cpp); the loading screen, and FWidgetRenderer for its preview (VLLoadingScreen.cpp)
		PrivateDependencyModuleNames.AddRange(new string[] { "NetCore", "Sockets" });   // multiplayer (VLNet.*): the fast array of buildings; this machine's address for the host's screen
		PrivateDependencyModuleNames.AddRange(new string[] { "EOSShared", "EOSSDK", "SocketSubsystemEOS", "OnlineSubsystemUtils" });   // internet play (VLOnline.*): Epic Online Services' sign-in, lobbies and relayed P2P connections
		PrivateDependencyModuleNames.Add("JsonUtilities");     // vl.SaveDump writes the match as JSON (VLSave.cpp)
		PrivateDependencyModuleNames.AddRange(new string[] { "MeshDescription", "StaticMeshDescription" });   // the shorelines are built as static meshes when a map opens (VLShore.cpp)
		PrivateDependencyModuleNames.AddRange(new string[] { "Chaos", "GeometryCollectionEngine", "AssetRegistry" });   // a destroyed building as a Chaos Geometry Collection, the input FluidNinja's destructibles reader takes (VLDestruction.cpp; the second-generation maps)
		PrivateDependencyModuleNames.AddRange(new string[] { "Niagara", "PhysicsCore" });   // battle effects from the Niagara library /Game/FX/vfx (VLFX.*); the falling sections of a destroyed building (VLDestruction.*); the water's wakes, spray and splashes (VLWaterFX.cpp); the torch flames and the fireflies (VLTorch.cpp, VLDayNight.cpp)
		PublicDependencyModuleNames.Add("DeveloperSettings");   // FluidNinja's tuning in Project Settings (UVLNinjaSettings, VLNinja.h)
	}
}
