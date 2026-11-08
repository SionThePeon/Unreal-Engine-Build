// Copyright Epic Games, Inc. All Rights Reserved.

#include "GopherGIS_PluginCommands.h"

#define LOCTEXT_NAMESPACE "FGopherGIS_PluginModule"

void FGopherGIS_PluginCommands::RegisterCommands()
{
	UI_COMMAND(PluginAction, "GopherGIS_Plugin", "Execute GopherGIS_Plugin action", EUserInterfaceActionType::Button, FInputChord());
}

#undef LOCTEXT_NAMESPACE
