//
// FPEnvironment_QNX.h
//
// Library: Foundation
// Package: Core
// Module:  FPEnvironment
//
// Definitions of class FPEnvironmentImpl for QNX.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_FPEnvironment_QNX_INCLUDED
#define Foundation_FPEnvironment_QNX_INCLUDED


#include "Poco/Foundation.h"
#include <fenv.h>
#include <cmath>


namespace Poco {


class Foundation_API FPEnvironmentImpl
{
protected:
	enum RoundingModeImpl
	{
		FP_ROUND_DOWNWARD_IMPL   = FE_DOWNWARD,
		FP_ROUND_UPWARD_IMPL     = FE_UPWARD,
		FP_ROUND_TONEAREST_IMPL  = FE_TONEAREST,
		FP_ROUND_TOWARDZERO_IMPL = FE_TOWARDZERO
	};
	enum FlagImpl
	{
		FP_DIVIDE_BY_ZERO_IMPL = FE_DIVBYZERO,
		FP_INEXACT_IMPL        = FE_INEXACT,
		FP_OVERFLOW_IMPL       = FE_OVERFLOW,
		FP_UNDERFLOW_IMPL      = FE_UNDERFLOW,
		FP_INVALID_IMPL        = FE_INVALID
	};
	FPEnvironmentImpl();
	FPEnvironmentImpl(const FPEnvironmentImpl& env);
	~FPEnvironmentImpl();
	FPEnvironmentImpl& operator = (const FPEnvironmentImpl& env);
	void keepCurrentImpl();
	static void clearFlagsImpl();
	[[nodiscard]] static bool isFlagImpl(FlagImpl flag);
	static void setRoundingModeImpl(RoundingModeImpl mode);
	[[nodiscard]] static RoundingModeImpl getRoundingModeImpl();
	[[nodiscard]] static bool isInfiniteImpl(float value);
	[[nodiscard]] static bool isInfiniteImpl(double value);
	[[nodiscard]] static bool isInfiniteImpl(long double value);
	[[nodiscard]] static bool isNaNImpl(float value);
	[[nodiscard]] static bool isNaNImpl(double value);
	[[nodiscard]] static bool isNaNImpl(long double value);
	[[nodiscard]] static float copySignImpl(float target, float source);
	[[nodiscard]] static double copySignImpl(double target, double source);
	[[nodiscard]] static long double copySignImpl(long double target, long double source);

private:
	fenv_t _env;
};


//
// inlines
//
inline bool FPEnvironmentImpl::isInfiniteImpl(float value)
{
	using namespace std;
	return isinf(value) != 0;
}


inline bool FPEnvironmentImpl::isInfiniteImpl(double value)
{
	using namespace std;
	return isinf(value) != 0;
}


inline bool FPEnvironmentImpl::isInfiniteImpl(long double value)
{
	using namespace std;
	return isinf(static_cast<double>(value)) != 0;
}


inline bool FPEnvironmentImpl::isNaNImpl(float value)
{
	using namespace std;
	return isnan(value) != 0;
}


inline bool FPEnvironmentImpl::isNaNImpl(double value)
{
	using namespace std;
	return isnan(value) != 0;
}


inline bool FPEnvironmentImpl::isNaNImpl(long double value)
{
	using namespace std;
	return isnan(static_cast<double>(value)) != 0;
}


inline float FPEnvironmentImpl::copySignImpl(float target, float source)
{
	using namespace std;
	return copysignf(target, source);
}


inline double FPEnvironmentImpl::copySignImpl(double target, double source)
{
	using namespace std;
	return copysign(target, source);
}


} // namespace Poco


#endif // Foundation_FPEnvironment_QNX_INCLUDED
