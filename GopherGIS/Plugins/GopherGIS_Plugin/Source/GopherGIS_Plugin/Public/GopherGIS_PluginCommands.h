// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Framework/Commands/Commands.h"
#include "GopherGIS_PluginStyle.h"

class FGopherGIS_PluginCommands : public TCommands<FGopherGIS_PluginCommands>
{
public:

	FGopherGIS_PluginCommands()
		: TCommands<FGopherGIS_PluginCommands>(TEXT("GopherGIS_Plugin"), NSLOCTEXT("Contexts", "GopherGIS_Plugin", "GopherGIS_Plugin Plugin"), NAME_None, FGopherGIS_PluginStyle::GetStyleSetName())
	{
	}

	// TCommands<> interface
	virtual void RegisterCommands() override;

public:
	TSharedPtr< FUICommandInfo > PluginAction;
};
