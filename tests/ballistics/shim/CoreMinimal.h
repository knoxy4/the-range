// Just enough of Unreal's core types to compile Source/TheRange/OverwatchBallistics.cpp unmodified with g++.
// Test-only. Floats stay floats and FVector stays double, as in UE 5, so the arithmetic matches the game's.
#pragma once
#include <cmath>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

typedef int32_t int32;
typedef uint8_t uint8;
typedef char TCHAR;
#define TEXT(x) x
#define PI (3.1415926535897932f)
#define UE_ARRAY_COUNT(a) (int32(sizeof(a) / sizeof((a)[0])))
#define UE_LOG(...) do {} while (0)
#define DECLARE_LOG_CATEGORY_EXTERN(...)
#define SCENE_QUERY_STAT(x) 0
enum ECollisionChannel { ECC_Visibility };

struct FString {};
struct FColor { FColor(uint8, uint8, uint8) {} };
struct FLinearColor { static FLinearColor FromSRGBColor(const FColor&) { return FLinearColor(); } };

struct FMath
{
	template <class T> static T Max(T A, T B) { return A > B ? A : B; }
	template <class T> static T Clamp(T X, T Lo, T Hi) { return X < Lo ? Lo : (X > Hi ? Hi : X); }
	template <class T, class U> static T Lerp(T A, T B, U Alpha) { return T(A + Alpha * (B - A)); }
	static float Pow(float A, float B) { return std::pow(A, B); }
	static float Atan2(float Y, float X) { return std::atan2(Y, X); }
	static float Cos(float X) { return std::cos(X); }
	static float Sin(float X) { return std::sin(X); }
	static float DegreesToRadians(float D) { return D * (PI / 180.f); }
	static float RadiansToDegrees(float R) { return R * (180.f / PI); }
	static bool IsNearlyZero(float X) { return std::fabs(X) <= 1.e-8f; }
};

struct FVector
{
	double X = 0, Y = 0, Z = 0;
	FVector() {}
	FVector(double InX, double InY, double InZ) : X(InX), Y(InY), Z(InZ) {}
	static const FVector ZeroVector, ForwardVector, RightVector, UpVector;
	FVector operator+(const FVector& O) const { return FVector(X + O.X, Y + O.Y, Z + O.Z); }
	FVector operator-(const FVector& O) const { return FVector(X - O.X, Y - O.Y, Z - O.Z); }
	FVector operator-() const { return FVector(-X, -Y, -Z); }
	FVector operator*(double S) const { return FVector(X * S, Y * S, Z * S); }
	FVector& operator+=(const FVector& O) { X += O.X; Y += O.Y; Z += O.Z; return *this; }
	bool operator!=(const FVector& O) const { return X != O.X || Y != O.Y || Z != O.Z; }
	bool operator==(const FVector& O) const { return !(*this != O); }
	double operator[](int32 I) const { return I == 0 ? X : (I == 1 ? Y : Z); }
	double Size() const { return std::sqrt(X * X + Y * Y + Z * Z); }
	bool IsNearlyZero() const { return std::fabs(X) <= 1.e-4 && std::fabs(Y) <= 1.e-4 && std::fabs(Z) <= 1.e-4; }
	FVector GetSafeNormal() const { const double S2 = X * X + Y * Y + Z * Z; if (S2 < 1.e-8) { return FVector(); } const double I = 1.0 / std::sqrt(S2); return FVector(X * I, Y * I, Z * I); }
	static FVector CrossProduct(const FVector& A, const FVector& B) { return FVector(A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X); }
	static double DotProduct(const FVector& A, const FVector& B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
	static double Dist2D(const FVector& A, const FVector& B) { return std::hypot(A.X - B.X, A.Y - B.Y); }
};
inline const FVector FVector::ZeroVector(0, 0, 0);
inline const FVector FVector::ForwardVector(1, 0, 0);
inline const FVector FVector::RightVector(0, 1, 0);
inline const FVector FVector::UpVector(0, 0, 1);

template <class T> struct TArray
{
	std::vector<T> V;
	TArray() {}
	TArray(std::initializer_list<T> L) : V(L) {}
	void Reset() { V.clear(); }
	void Add(const T& X) { V.push_back(X); }
	const T& Last() const { return V.back(); }
	int32 Num() const { return int32(V.size()); }
	const T& operator[](int32 I) const { return V[size_t(I)]; }
};

template <class Sig> using TFunctionRef = std::function<Sig>;

class AActor;
struct FHitResult { bool bBlockingHit = false; FVector ImpactPoint; };
struct FCollisionQueryParams
{
	bool bReturnPhysicalMaterial = false;
	FCollisionQueryParams(int, bool) {}
	void AddIgnoredActors(const TArray<AActor*>&) {}
};
