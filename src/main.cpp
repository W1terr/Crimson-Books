#include "Camera.h"
#include "Menu.h"
#include "Reader.h"
#include "Settings.h"
#include "SmoothCam.h"

namespace
{
	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kPostLoad:
			SmoothCam::Listen();
			break;
		case SKSE::MessagingInterface::kPostPostLoad:
			SmoothCam::Request();
			break;
		case SKSE::MessagingInterface::kInputLoaded:
			Reader::OnInputLoaded();
			break;
		case SKSE::MessagingInterface::kDataLoaded:
			Reader::OnDataLoaded();
			Menu::Register();
			break;
		case SKSE::MessagingInterface::kPreLoadGame:
			Reader::Reset();
			break;
		case SKSE::MessagingInterface::kNewGame:
			Reader::Reset();
			SKSE::GetTaskInterface()->AddTask(Camera::InstallLateHook);  // after SmoothCam hooked the camera
			break;
		case SKSE::MessagingInterface::kPostLoadGame:
			SKSE::GetTaskInterface()->AddTask(Camera::InstallLateHook);
			break;
		default:
			break;
		}
	}
}

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse, { .trampoline = true, .trampolineSize = 512 });
	logs::info("Crimson Books {} loading, game {}", SKSE::PluginDeclaration::GetSingleton()->GetVersion().string(), REL::Module::get().version().string());
	Settings::Load();
	Reader::InstallHooks();

	SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
	return true;
}
