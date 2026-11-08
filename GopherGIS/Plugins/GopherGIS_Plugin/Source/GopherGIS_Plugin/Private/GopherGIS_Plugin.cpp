// Copyright Epic Games, Inc. All Rights Reserved.

#include "GopherGIS_Plugin.h"
#include "GopherGIS_PluginStyle.h"
#include "GopherGIS_PluginCommands.h"
#include "Misc/MessageDialog.h"
#include "ToolMenus.h"

static const FName GopherGIS_PluginTabName("GopherGIS_Plugin");

#define LOCTEXT_NAMESPACE "FGopherGIS_PluginModule"

void FGopherGIS_PluginModule::StartupModule()
{
	// This code will execute after your module is loaded into memory; the exact timing is specified in the .uplugin file per-module
	
	FGopherGIS_PluginStyle::Initialize();
	FGopherGIS_PluginStyle::ReloadTextures();

	FGopherGIS_PluginCommands::Register();
	
	PluginCommands = MakeShareable(new FUICommandList);

	PluginCommands->MapAction(
		FGopherGIS_PluginCommands::Get().PluginAction,
		FExecuteAction::CreateRaw(this, &FGopherGIS_PluginModule::PluginButtonClicked),
		FCanExecuteAction());

	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FGopherGIS_PluginModule::RegisterMenus));
}

void FGopherGIS_PluginModule::ShutdownModule()
{
	// This function may be called during shutdown to clean up your module.  For modules that support dynamic reloading,
	// we call this function before unloading the module.

	UToolMenus::UnRegisterStartupCallback(this);

	UToolMenus::UnregisterOwner(this);

	FGopherGIS_PluginStyle::Shutdown();

	FGopherGIS_PluginCommands::Unregister();
}

void FGopherGIS_PluginModule::PluginButtonClicked()
{
	// Put your "OnButtonClicked" stuff here
	FText DialogText = FText::Format(
							LOCTEXT("PluginButtonDialogText", "Add code to {0} in {1} to override this button's actions"),
							FText::FromString(TEXT("FGopherGIS_PluginModule::PluginButtonClicked()")),
							FText::FromString(TEXT("GopherGIS_Plugin.cpp"))
					   );
	FMessageDialog::Open(EAppMsgType::Ok, DialogText);
}

void FGopherGIS_PluginModule::RegisterMenus()
{
	// Owner will be used for cleanup in call to UToolMenus::UnregisterOwner
	FToolMenuOwnerScoped OwnerScoped(this);

	{
		UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Window");
		{
			FToolMenuSection& Section = Menu->FindOrAddSection("WindowLayout");
			Section.AddMenuEntryWithCommandList(FGopherGIS_PluginCommands::Get().PluginAction, PluginCommands);
		}
	}

	{
		UToolMenu* ToolbarMenu = UToolMenus::Get()->ExtendMenu("LevelEditor.LevelEditorToolBar.PlayToolBar");
		{
			FToolMenuSection& Section = ToolbarMenu->FindOrAddSection("PluginTools");
			{
				FToolMenuEntry& Entry = Section.AddEntry(FToolMenuEntry::InitToolBarButton(FGopherGIS_PluginCommands::Get().PluginAction));
				Entry.SetCommandList(PluginCommands);
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FGopherGIS_PluginModule, GopherGIS_Plugin)