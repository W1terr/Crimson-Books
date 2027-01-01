#include "Camera.h"
#include "Compatibility.h"
#include "EasyText.h"
#include "Menu.h"
#include "Overlays.h"
#include "Reader.h"
#include "ScholarsHabit.h"
#include "Settings.h"
#include "SmoothCam.h"
#include "SpellLearning.h"
#include "SpellTutor.h"

namespace
{
	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kPostLoad:
			SmoothCam::Listen();
			EasyText::Install();
			Overlays::WatchMenuFramework();
			break;
		case SKSE::MessagingInterface::kPostPostLoad:
			logs::info("Start: all plugins are loaded");
			SmoothCam::Request();
			break;
		case SKSE::MessagingInterface::kInputLoaded:
			logs::info("Start: the input is ready");
			Reader::OnInputLoaded();
			break;
		case SKSE::MessagingInterface::kDataLoaded:
			logs::info("Start: the game's data is loaded");
			Reader::OnDataLoaded();
			EasyText::Register();
			SpellTutor::Install();
			SpellLearning::Install();
			ScholarsHabit::Install();
			Compatibility::Install();
			Menu::Register();
			logs::info("Start: done");
			break;
		case SKSE::MessagingInterface::kSaveGame:
			Reader::BeforeSave();
			SpellTutor::BeforeSave();
			SpellLearning::BeforeSave();
			break;
		case SKSE::MessagingInterface::kPreLoadGame:
			Reader::Reset();
			break;
		case SKSE::MessagingInterface::kNewGame:
			Reader::Reset();
			SKSE::GetTaskInterface()->AddTask(Camera::InstallLateHook);  // after SmoothCam hooked the camera
			break;
		case SKSE::MessagingInterface::kPostLoadGame:
			Reader::AfterLoad();
			SKSE::GetTaskInterface()->AddTask(Camera::InstallLateHook);
			break;
		default:
			break;
		}
	}
}

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse, { .trampoline = true, .trampolineSize = 1536 });
	logs::info("Crimson Books {} loading, game {}", SKSE::PluginDeclaration::GetSingleton()->GetVersion().string(), REL::Module::get().version().string());
	if (REL::Module::IsVR()) {
		// (the hands are the player's own there, and the VR address library lacks functions the reading needs)
		logs::warn("Skyrim VR is not supported: the mod stays off, books open as usual");
		return true;
	}
	Settings::Load();
	Reader::InstallHooks();
	Overlays::Install();
	Overlays::WatchMenuFramework();

	SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
	return true;
}
