// Copyright Epic Games, Inc. All Rights Reserved.

#include "GopherGIS_PluginStyle.h"
#include "GopherGIS_Plugin.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/SlateStyleRegistry.h"
#include "Slate/SlateGameResources.h"
#include "Interfaces/IPluginManager.h"
#include "Styling/SlateStyleMacros.h"

#define RootToContentDir Style->RootToContentDir

TSharedPtr<FSlateStyleSet> FGopherGIS_PluginStyle::StyleInstance = nullptr;

void FGopherGIS_PluginStyle::Initialize()
{
	if (!StyleInstance.IsValid())
	{
		StyleInstance = Create();
		FSlateStyleRegistry::RegisterSlateStyle(*StyleInstance);
	}
}

void FGopherGIS_PluginStyle::Shutdown()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*StyleInstance);
	ensure(StyleInstance.IsUnique());
	StyleInstance.Reset();
}

FName FGopherGIS_PluginStyle::GetStyleSetName()
{
	static FName StyleSetName(TEXT("GopherGIS_PluginStyle"));
	return StyleSetName;
}


const FVector2D Icon16x16(16.0f, 16.0f);
const FVector2D Icon20x20(20.0f, 20.0f);
const FVector2D Icon40x40(40.0f,40.0f);

TSharedRef< FSlateStyleSet > FGopherGIS_PluginStyle::Create()
{
	TSharedRef< FSlateStyleSet > Style = MakeShareable(new FSlateStyleSet("GopherGIS_PluginStyle"));
	Style->SetContentRoot(IPluginManager::Get().FindPlugin("GopherGIS_Plugin")->GetBaseDir() / TEXT("Resources"));

	Style->Set("GopherGIS_Plugin.PluginAction", new IMAGE_BRUSH(TEXT("Icon128"), Icon40x40));
	return Style;
}

void FGopherGIS_PluginStyle::ReloadTextures()
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().GetRenderer()->ReloadTextureResources();
	}
}

const ISlateStyle& FGopherGIS_PluginStyle::Get()
{
	return *StyleInstance;
}