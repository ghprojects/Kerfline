// Kerf Slicer - profiler storage (see KfProfile.h).
#include "KfProfile.h"

namespace KfProf
{
	double GMs[Count] = {};
	int32 GCalls[Count] = {};
	double GMax[Count] = {};
	const TCHAR* Name(int32 S)
	{
		static const TCHAR* N[Count] = { TEXT("player tick (total)"), TEXT("  aim point"), TEXT("  fire cutter"), TEXT("enemy AI + bones"),
			TEXT("CPU skinning"), TEXT("mesh upload"), TEXT("skinned ray tests"), TEXT("debris ticks"), TEXT("cut commits"),
			TEXT("  spawn piece"), TEXT("    piece collision"), TEXT("  wounded body rebuild"), TEXT("  dead body bake") };
		return S >= 0 && S < Count ? N[S] : TEXT("?");
	}
}
