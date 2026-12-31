#pragma once
#include "CoreMinimal.h"
// Console variables as a name -> value registry, so a test can set ow.Wind, ow.Step and the rest by name.
inline std::map<std::string, float*>& ShimCVars() { static std::map<std::string, float*> M; return M; }
template <class T> struct TAutoConsoleVariable
{
	T Value;
	TAutoConsoleVariable(const TCHAR* Name, T Default, const TCHAR*) : Value(Default) { ShimCVars()[Name] = &Value; }
	T GetValueOnAnyThread() const { return Value; }
};
