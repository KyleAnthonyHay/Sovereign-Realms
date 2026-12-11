#include "SovereignRealms.h"
#include "VLLoadingScreen.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogSovereignRealms);

class FSovereignRealmsModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		VLLoadingScreen::Startup();
	}

	virtual void ShutdownModule() override
	{
		VLLoadingScreen::Shutdown();
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE(FSovereignRealmsModule, SovereignRealms, "SovereignRealms");
