// Copyright Epic Games, Inc. All Rights Reserved.

#include "GopherGIS_Plugin.h"
#include "GopherGIS_PluginStyle.h"
#include "GopherGIS_PluginCommands.h"
#include "Misc/MessageDialog.h"
#include "ToolMenus.h"

#include "SGopherGISPanel.h"
#include "GopherGISLibrary.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"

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

	// The GopherGIS DLL itself is only loaded the first time the panel fetches data.
	GopherGISLibrary = MakeShared<FGopherGISLibrary>();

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

	GopherGISLibrary.Reset();
}

void FGopherGIS_PluginModule::PluginButtonClicked()
{
	TSharedRef<SWindow> PanelWindow =
		SNew(SWindow)
		.Title(LOCTEXT("GopherGISWindowTitle", "GopherGIS"))
		.ClientSize(FVector2D(760.0f, 540.0f))
		.MinWidth(640.0f)
		.MinHeight(440.0f)
		.SupportsMaximize(false)
		.SupportsMinimize(false)
		[
			// Create our custom widget as the window's content.
			SNew(SGopherGISPanel)
			.Library(GopherGISLibrary)
		];
		FSlateApplication::Get().AddWindow(PanelWindow);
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
