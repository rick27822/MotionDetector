// modules/pose/onnx/ort_shim.h —— 在 MinGW 下补齐 MSVC 专用的 SAL 注解与 _stdcall 拼写，
// 然后引入 ONNX Runtime 官方 C API 头。
//
// 只用 C API：运行时通过 QLibrary 动态解析 OrtGetApiBase，
// 因此编译期不需要 onnxruntime 的 import 库，运行期把 onnxruntime.dll 放到 exe 旁边即可。
#pragma once

#if defined(__MINGW32__) || defined(__MINGW64__)
#define _stdcall __stdcall
#define _Frees_ptr_opt_
#define _Frees_ptr_
#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _Inout_
#define _Inout_opt_
#define _In_z_
#define _Outptr_
#define _Outptr_opt_
#define _Ret_maybenull_
#define _Check_return_
#define _Success_(x)
#define _Must_inspect_result_
#define _Printf_format_string_
#define _Analysis_assume_(x)
#define _Use_decl_annotations_
#endif

#include "onnxruntime_c_api.h"
