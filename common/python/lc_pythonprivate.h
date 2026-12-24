#pragma once

// Qt defines slots as a macro. CPython and pybind11 headers must see it unset.
#pragma push_macro("slots")
#undef slots

// Windows debug builds of LeoCAD use the release CPython ABI. The official
// NuGet package supplies python313.lib and python313.dll only.
#if defined(_MSC_VER) && defined(_DEBUG)
#pragma push_macro("_DEBUG")
#undef _DEBUG
#define LC_RESTORE_PYTHON_DEBUG_MACRO
#endif

#include <Python.h>
#include <pybind11/embed.h>
#include <pybind11/stl.h>
#include <pybind11/typing.h>

#ifdef LC_RESTORE_PYTHON_DEBUG_MACRO
#pragma pop_macro("_DEBUG")
#undef LC_RESTORE_PYTHON_DEBUG_MACRO
#endif

#pragma pop_macro("slots")
