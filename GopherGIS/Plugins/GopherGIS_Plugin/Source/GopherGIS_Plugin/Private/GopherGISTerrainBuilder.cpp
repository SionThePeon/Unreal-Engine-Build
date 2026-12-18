#include "GopherGISTerrainBuilder.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "GopherGISLighting.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "Landscape.h"
#include "LandscapeEdit.h"
#include "LandscapeEditLayer.h"
#include "LandscapeInfo.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "GopherGISTerrainBuilder"

namespace
{
const FName TerrainActorTag(TEXT("GopherGIS.GeneratedTerrain"));

// The exporter writes 505 samples per side, including both ends of the 504 quads.
constexpr int32 SectionQuads = 63;
constexpr int32 Quads = 8 * SectionQuads;

ALandscape* FindGeneratedLandscape(UWorld* World)
{
	for (TActorIterator<ALandscape> It(World); It; ++It)
	{
		if (It->GetLevel() == World->GetCurrentLevel() && It->ActorHasTag(TerrainActorTag))
		{
			return *It;
		}
	}
	return nullptr;
}

AStaticMeshActor* FindLegacyTerrainActor(UWorld* World)
{
	AStaticMeshActor* Previous = nullptr;
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		AStaticMeshActor* Actor = *It;
		if (Actor->GetLevel() != World->GetCurrentLevel())
		{
			continue;
		}
		if (Actor->ActorHasTag(TerrainActorTag))
		{
			return Actor;
		}
		const UStaticMesh* Mesh = Actor->GetStaticMeshComponent()->GetStaticMesh();
		if (Mesh && Actor->GetActorLabel() == TEXT("GopherGIS_Terrain")
			&& (Mesh->GetPathName() == TEXT("/Engine/BasicShapes/Plane.Plane")
				|| Mesh->GetOutermost()->GetName().StartsWith(TEXT("/Game/GopherGIS/Terrain_"))))
		{
			Previous = Actor;
		}
	}
	return Previous;
}

struct FHeightmapScale
{
	double EastWest = 0;
	double NorthSouth = 0;
	double Z = 0;
	double DatumCm = 0;
	FString ElevationSource;
};

bool ReadHeightmapScale(const FGopherGISTerrainRequest& Request, FHeightmapScale& Scale, FText& Error)
{
	FString Json;
	TSharedPtr<FJsonObject> Root;
	const FString MetadataPath = FPaths::ChangeExtension(Request.HeightmapPath, TEXT("json"));
	if (!FFileHelper::LoadFileToString(Json, *MetadataPath)
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root)
		|| !Root.IsValid())
	{
		Error = LOCTEXT("MissingMetadata", "The elevation exporter did not produce readable heightmap metadata.");
		return false;
	}

	const TSharedPtr<FJsonObject>* Bounds = nullptr;
	FVector4d Corners;
	if (!Root->TryGetObjectField(TEXT("boundsDegrees"), Bounds)
		|| !(*Bounds)->TryGetNumberField(TEXT("north"), Corners.X)
		|| !(*Bounds)->TryGetNumberField(TEXT("west"), Corners.Y)
		|| !(*Bounds)->TryGetNumberField(TEXT("south"), Corners.Z)
		|| !(*Bounds)->TryGetNumberField(TEXT("east"), Corners.W))
	{
		Error = LOCTEXT("InvalidBounds", "The heightmap JSON is missing valid bounds or scale values.");
		return false;
	}

	const TSharedPtr<FJsonObject>* Landscape = nullptr;
	if (!Root->TryGetObjectField(TEXT("landscape"), Landscape)
		|| !(*Landscape)->TryGetNumberField(TEXT("eastWestScale"), Scale.EastWest)
		|| !(*Landscape)->TryGetNumberField(TEXT("northSouthScale"), Scale.NorthSouth)
		|| !(*Landscape)->TryGetNumberField(TEXT("zScale"), Scale.Z)
		|| !(*Landscape)->TryGetNumberField(TEXT("actorZCm"), Scale.DatumCm)
		|| !FMath::IsFinite(Scale.EastWest) || Scale.EastWest <= 0
		|| !FMath::IsFinite(Scale.NorthSouth) || Scale.NorthSouth <= 0
		|| !FMath::IsFinite(Scale.Z) || Scale.Z <= 0
		|| !FMath::IsFinite(Scale.DatumCm))
	{
		Error = LOCTEXT("InvalidMetadata", "The heightmap JSON is missing valid bounds or scale values.");
		return false;
	}
	if (!Corners.Equals(Request.BoundsDegrees, 1.e-8))
	{
		Error = LOCTEXT("BoundsMismatch", "The heightmap covers a different area. Preview the same center, width and height used for the export.");
		return false;
	}
	Root->TryGetStringField(TEXT("elevationSource"), Scale.ElevationSource);
	return true;
}

bool ReadHeightmap(const FString& Path, FImage& Image)
{
	TArray64<uint8> Data;
	if (!FFileHelper::LoadFileToArray(Data, *Path))
	{
		return false;
	}
	IImageWrapperModule& ImageWrapper = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const TSharedPtr<IImageWrapper> PNG = ImageWrapper.CreateImageWrapper(EImageFormat::PNG);
	// Bound the number of vertices created from a selected file.
	constexpr int64 MaxTerrainPngDimension = 1025;
	return PNG.IsValid() && PNG->SetCompressed(Data.GetData(), Data.Num())
		&& PNG->GetBitDepth() == 16 && PNG->GetFormat() == ERGBFormat::Gray
		&& PNG->GetWidth() >= 2 && PNG->GetWidth() <= MaxTerrainPngDimension
		&& PNG->GetHeight() >= 2 && PNG->GetHeight() <= MaxTerrainPngDimension
		&& ImageWrapper.DecompressImage(Data.GetData(), Data.Num(), Image) && Image.Format == ERawImageFormat::G16;
}

template<typename AssetType>
AssetType* CreateTerrainAsset(const FString& Folder, const TCHAR* Name)
{
	UPackage* Package = CreatePackage(*(Folder / Name));
	return NewObject<AssetType>(Package, Name, RF_Public | RF_Standalone | RF_Transactional);
}

UMaterial* MakeSatelliteMaterial(const FString& Folder, const FGopherGISTerrainRequest& Request, UTexture2D*& Texture)
{
	TArray<uint8> BGRA(Request.ImageryRGBA);
	for (int32 Pixel = 0; Pixel < BGRA.Num(); Pixel += 4)
	{
		Swap(BGRA[Pixel], BGRA[Pixel + 2]);
	}
	Texture = CreateTerrainAsset<UTexture2D>(Folder, TEXT("T_Satellite"));
	Texture->Source.Init(Request.ImagerySize.X, Request.ImagerySize.Y, 1, 1, TSF_BGRA8, BGRA.GetData());
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;
	Texture->SRGB = true;
	Texture->PostEditChange();

	UMaterial* Material = CreateTerrainAsset<UMaterial>(Folder, TEXT("M_Satellite"));
	Material->SetShadingModel(MSM_DefaultLit);
	UMaterialExpressionTextureSample* Sampler = NewObject<UMaterialExpressionTextureSample>(Material);
	Sampler->Texture = Texture;
	Sampler->SamplerType = SAMPLERTYPE_Color;
	// Divide Landscape coordinates by the number of quads, then scale and shift into the imagery crop.
	UMaterialExpressionTextureCoordinate* Coords = NewObject<UMaterialExpressionTextureCoordinate>(Material);
	const FVector2D UVSize = Request.ImageryUVs.GetSize();
	Coords->UTiling = UVSize.X / Quads;
	Coords->VTiling = UVSize.Y / Quads;
	UMaterialExpressionConstant2Vector* Offset = NewObject<UMaterialExpressionConstant2Vector>(Material);
	Offset->R = Request.ImageryUVs.Min.X;
	Offset->G = Request.ImageryUVs.Min.Y;
	UMaterialExpressionAdd* UV = NewObject<UMaterialExpressionAdd>(Material);
	UV->A.Connect(0, Coords);
	UV->B.Connect(0, Offset);
	Sampler->Coordinates.Connect(0, UV);

	Material->GetExpressionCollection().AddExpression(Coords);
	Material->GetExpressionCollection().AddExpression(Offset);
	Material->GetExpressionCollection().AddExpression(UV);
	Material->GetExpressionCollection().AddExpression(Sampler);
	Material->GetEditorOnlyData()->BaseColor.Connect(0, Sampler);
	Material->GetEditorOnlyData()->Roughness.UseConstant = true;
	Material->GetEditorOnlyData()->Roughness.Constant = 0.95f;
	Material->PostEditChange();
	return Material;
}

void ImportLandscapeHeightmap(ALandscape& Landscape, TArrayView64<const uint16> Samples)
{
	// Unreal expects a map of height and paint data keyed by edit layer. An empty GUID is the base import.
	TMap<FGuid, TArray<uint16>> HeightData;
	HeightData.Add(FGuid(), TArray<uint16>(Samples.GetData(), static_cast<int32>(Samples.Num())));
	TMap<FGuid, TArray<FLandscapeImportLayerInfo>> PaintData;
	PaintData.Add(FGuid(), {});
	Landscape.Import(FGuid::NewGuid(), 0, 0, Quads, Quads, 1, SectionQuads, HeightData,
		TEXT(""), PaintData, ELandscapeImportAlphamapType::Additive, {});
	Landscape.Tags.AddUnique(TerrainActorTag);
	Landscape.SetActorLabel(TEXT("GopherGIS_Terrain"));
	if (ULandscapeInfo* Info = Landscape.GetLandscapeInfo())
	{
		Info->UpdateLayerInfoMap(&Landscape);
	}
}

void UpdateLandscapeHeightmap(ALandscape& Landscape, ULandscapeInfo& Info,
	const ULandscapeEditLayerBase& ElevationLayer, TArrayView64<const uint16> Samples)
{
	// Write to the base elevation layer so any separate sculpting layers stay in place.
	FLandscapeEditDataInterface Edit(&Info, ElevationLayer.GetGuid());
	Edit.SetHeightData(0, 0, Quads, Quads, Samples.GetData(), 0, true);
	Edit.Flush();
	Landscape.RequestLayersContentUpdateForceAll();
	Landscape.UpdateAllComponentMaterialInstances(true);
}
}

FGopherGISTerrainResult FGopherGISTerrainBuilder::Build(UWorld* World, const FGopherGISTerrainRequest& Request)
{
	FGopherGISTerrainResult Result;
	if (!World)
	{
		Result.Message = LOCTEXT("NoWorld", "No level is open to generate terrain in.");
		return Result;
	}
	if (!Request.ImageryUVs.bIsValid || Request.ImagerySize.X <= 0 || Request.ImagerySize.Y <= 0
		|| Request.ImageryRGBA.Num() != int64(Request.ImagerySize.X) * Request.ImagerySize.Y * 4)
	{
		Result.Message = LOCTEXT("NoImagery", "Preview the satellite imagery before generating terrain.");
		return Result;
	}

	FHeightmapScale Scale;
	if (!ReadHeightmapScale(Request, Scale, Result.Message))
	{
		return Result;
	}
	FImage Heightmap;
	if (!ReadHeightmap(Request.HeightmapPath, Heightmap))
	{
		Result.Message = LOCTEXT("InvalidHeightmap", "The elevation exporter did not produce a supported 16-bit grayscale PNG.");
		return Result;
	}

	if (Heightmap.SizeX != Quads + 1 || Heightmap.SizeY != Quads + 1)
	{
		Result.Message = LOCTEXT("WrongLandscapeSize", "The Landscape exporter must produce a 505 × 505 heightmap.");
		return Result;
	}

	ALandscape* Landscape = FindGeneratedLandscape(World);
	const bool bUpdating = Landscape != nullptr;
	ULandscapeInfo* Info = nullptr;
	const ULandscapeEditLayerBase* ElevationLayer = nullptr;
	if (bUpdating)
	{
		Info = Landscape->GetLandscapeInfo();
		ElevationLayer = Landscape->GetEditLayer(0);
		FIntRect Extent;
		if (!Info || !ElevationLayer || !Info->GetLandscapeExtent(Extent)
			|| Extent.Min != FIntPoint(0, 0) || Extent.Max != FIntPoint(Quads, Quads))
		{
			Result.Message = LOCTEXT("ChangedLandscape", "The generated Landscape's component layout or base layer has changed.");
			return Result;
		}
	}

	AStaticMeshActor* Legacy = nullptr;
	FRotator Rotation = FRotator::ZeroRotator;
	// A Landscape's origin is its corner. Work from the center so regeneration keeps it in place.
	const FVector LocalCenter(Quads * 0.5, Quads * 0.5, 0);
	FVector Center = Request.Origin;
	if (bUpdating)
	{
		Rotation = Landscape->GetActorRotation();
		Center = Landscape->GetActorTransform().TransformPosition(LocalCenter);
	}
	else
	{
		Legacy = FindLegacyTerrainActor(World);
		if (Legacy)
		{
			Rotation = Legacy->GetActorRotation();
			Center = Legacy->GetActorLocation();
		}
	}
	Center.Z = Request.Origin.Z + Scale.DatumCm;
	const FVector LandscapeScale(Scale.EastWest, Scale.NorthSouth, Scale.Z);
	const FVector Location = Center - Rotation.RotateVector(LocalCenter * LandscapeScale);
	if (!Landscape)
	{
		FActorSpawnParameters SpawnParameters;
		SpawnParameters.ObjectFlags |= RF_Transactional;
		Landscape = World->SpawnActor<ALandscape>(Location, Rotation, SpawnParameters);
		if (!Landscape)
		{
			Result.Message = LOCTEXT("SpawnFailed", "Unreal could not place the Landscape in the level.");
			return Result;
		}
	}

	const FString Folder = TEXT("/Game/GopherGIS/Terrain_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UTexture2D* Texture = nullptr;
	UMaterial* Material = MakeSatelliteMaterial(Folder, Request, Texture);
	Landscape->Modify();
	Landscape->SetActorLocation(Location);
	Landscape->SetActorRelativeScale3D(LandscapeScale);
	Landscape->LandscapeMaterial = Material;
	const auto Samples = Heightmap.AsG16();

	if (bUpdating)
	{
		UpdateLandscapeHeightmap(*Landscape, *Info, *ElevationLayer, Samples);
	}
	else
	{
		ImportLandscapeHeightmap(*Landscape, Samples);
		if (Legacy)
		{
			World->EditorDestroyActor(Legacy, true);
		}
	}

	for (UObject* Asset : {static_cast<UObject*>(Material), static_cast<UObject*>(Texture)})
	{
		FAssetRegistryModule::AssetCreated(Asset);
		Asset->MarkPackageDirty();
	}

	Result.Bounds = Landscape->GetComponentsBoundingBox(true);
	FGopherGISLighting::Setup(*World, Result.Bounds, Request.bIncludeSun);
	Landscape->MarkPackageDirty();
	Result.SpawnedActors.Add(Landscape);
	Result.Satellite = Texture;
	Result.bSuccess = true;
	if (bUpdating)
	{
		Result.Message = LOCTEXT("UpdatedLandscape", "Updated the Landscape elevation and satellite imagery.");
	}
	else
	{
		Result.Message = LOCTEXT("CreatedLandscape", "Created a Landscape with elevation and satellite imagery.");
	}
	if (!Scale.ElevationSource.IsEmpty())
	{
		Result.Message = FText::Format(LOCTEXT("LandscapeWithSource", "{0}\nElevation source: {1}"),
			Result.Message, FText::FromString(Scale.ElevationSource));
	}
	return Result;
}

#undef LOCTEXT_NAMESPACE
