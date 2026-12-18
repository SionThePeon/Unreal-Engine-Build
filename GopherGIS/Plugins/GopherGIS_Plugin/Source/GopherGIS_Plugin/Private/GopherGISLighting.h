#pragma once

#include "CoreMinimal.h"

class UWorld;

namespace FGopherGISLighting
{
	void Setup(UWorld& World, const FBox& Bounds, bool bIncludeSun);
}
