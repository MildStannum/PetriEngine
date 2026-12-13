#ifndef PE_SHADER_PARAMETERS_HLSL
#define PE_SHADER_PARAMETERS_HLSL

// Declares values that can change while the shader runs. The engine shows a widget for each of them.
//
//     PE_PARAMETERS_BEGIN(PExampleParameters)
//         PE_PARAMETER(float2, Center, (0.5, 0.5))
//         PE_PARAMETER_RANGE(float, Strength, 0.7, 0.0, 1.0)
//         PE_PARAMETER_COLOR(float3, Tint, (1.0, 0.9, 0.8))
//         PE_PARAMETER_TEXTURE(Pattern, White)
//     PE_PARAMETERS_END(PExampleParameters, Parameters);
//
// The shader reads them as Parameters.Strength. It can have one group, after the draw constants, which must hold
// "uint ParameterIndex;". A default is a number, true, false, or one number per component in parentheses. A single
// number sets every component. Expressions are not supported, because the engine reads the defaults.
//
// A texture becomes a uint, the index for ResourceDescriptorHeap. Materials set it. Its default is White, Black or
// Normal, which is a flat normal map. Passes always get the default.

// The engine compiles the shader as it is, then with PE_REFLECT_PARAMETERS to learn the types and the offsets, and
// preprocesses it with PE_LIST_PARAMETERS to learn the rest.
#if defined(PE_LIST_PARAMETERS)

#define PE_PARAMETERS_BEGIN(Type)
#define PE_PARAMETER(Type, Name, Default) @PE_PARAMETER|Value|Name|Default|@
#define PE_PARAMETER_RANGE(Type, Name, Default, Min, Max) @PE_PARAMETER|Range|Name|Default|Min|Max|@
#define PE_PARAMETER_COLOR(Type, Name, Default) @PE_PARAMETER|Color|Name|Default|@
#define PE_PARAMETER_TEXTURE(Name, Default) @PE_PARAMETER|Texture|Name|Default|@
#define PE_PARAMETERS_END(Type, Name)

#else

// The constant makes a second group an error.
#define PE_PARAMETERS_BEGIN(Type) static const uint OneParameterGroupPerShader = 0; struct Type {
#define PE_PARAMETER(Type, Name, Default) Type Name;
#define PE_PARAMETER_RANGE(Type, Name, Default, Min, Max) Type Name;
#define PE_PARAMETER_COLOR(Type, Name, Default) Type Name;
#define PE_PARAMETER_TEXTURE(Name, Default) uint Name;

#if defined(PE_REFLECT_PARAMETERS)
// The global root signature has no b4. This code never runs.
#define PE_PARAMETERS_END(Type, Name) }; ConstantBuffer<Type> Name : register(b4)
#else
#define PE_PARAMETERS_END(Type, Name) }; static const ConstantBuffer<Type> Name = ResourceDescriptorHeap[ParameterIndex]
#endif

#endif

#endif
