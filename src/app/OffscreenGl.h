#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

/** 창 없이 그래픽 카드로 그리는 자리 (OpenGL 4.3). 3D 드럼 그림(SceneRenderer)이 쓴다.

    opengl32.dll은 열 때 부른다. 그래서 영상을 만들지 않으면 프로그램을 켜는 시간에 닿지 않는다.
    open부터 없앨 때까지 한 스레드에서만 쓴다. */
class OffscreenGl
{
public:
    OffscreenGl();
    ~OffscreenGl();

    /** 실패하면 이유를 돌려주고, 성공하면 빈 글. */
    std::string open();

    /** 그래픽 카드의 이름 (보고서용). */
    std::string describe() const;

    /** 숨은 창에 온 메시지를 비운다. 오래 그리는 동안 가끔 불러야 다른 프로그램이 이 창의 답을 기다리지 않는다. */
    void pumpMessages();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

/** 쓰는 OpenGL 함수들. OffscreenGl::open이 채운다. */
namespace gl
{

using Sync = struct __GLsync*;

#define HVD_GL_FUNCTIONS(X) \
    X (void, ActiveTexture, (unsigned unit)) \
    X (void, AttachShader, (unsigned program, unsigned shader)) \
    X (void, BindBuffer, (unsigned target, unsigned buffer)) \
    X (void, BindFramebuffer, (unsigned target, unsigned framebuffer)) \
    X (void, BindTexture, (unsigned target, unsigned texture)) \
    X (void, BindVertexArray, (unsigned array)) \
    X (void, BlendFunc, (unsigned source, unsigned destination)) \
    X (void, BufferData, (unsigned target, std::ptrdiff_t size, const void* data, unsigned usage)) \
    X (unsigned, CheckFramebufferStatus, (unsigned target)) \
    X (void, Clear, (unsigned mask)) \
    X (void, ClearColor, (float red, float green, float blue, float alpha)) \
    X (void, ColorMask, (unsigned char red, unsigned char green, unsigned char blue, unsigned char alpha)) \
    X (void, CompileShader, (unsigned shader)) \
    X (unsigned, CreateProgram, ()) \
    X (unsigned, CreateShader, (unsigned type)) \
    X (void, DeleteBuffers, (int count, const unsigned* buffers)) \
    X (void, DeleteFramebuffers, (int count, const unsigned* framebuffers)) \
    X (void, DeleteProgram, (unsigned program)) \
    X (void, DeleteShader, (unsigned shader)) \
    X (void, DeleteTextures, (int count, const unsigned* textures)) \
    X (void, DeleteVertexArrays, (int count, const unsigned* arrays)) \
    X (void, DepthFunc, (unsigned function)) \
    X (void, DepthMask, (unsigned char write)) \
    X (void, Disable, (unsigned capability)) \
    X (void, DrawArrays, (unsigned mode, int first, int count)) \
    X (void, DrawBuffers, (int count, const unsigned* buffers)) \
    X (void, DrawElements, (unsigned mode, int count, unsigned type, const void* offset)) \
    X (void, DrawElementsInstanced, (unsigned mode, int count, unsigned type, const void* offset, int instances)) \
    X (void, Enable, (unsigned capability)) \
    X (void, EnableVertexAttribArray, (unsigned index)) \
    X (void, Finish, ()) \
    X (void, Flush, ()) \
    X (void, FramebufferTexture2D, (unsigned target, unsigned attachment, unsigned textureTarget, unsigned texture, int level)) \
    X (void, FramebufferTextureLayer, (unsigned target, unsigned attachment, unsigned texture, int level, int layer)) \
    X (void, GenBuffers, (int count, unsigned* buffers)) \
    X (void, GenFramebuffers, (int count, unsigned* framebuffers)) \
    X (void, GenTextures, (int count, unsigned* textures)) \
    X (void, GenVertexArrays, (int count, unsigned* arrays)) \
    X (unsigned, GetError, ()) \
    X (void, GetProgramInfoLog, (unsigned program, int size, int* length, char* text)) \
    X (void, GetProgramiv, (unsigned program, unsigned name, int* value)) \
    X (void, GetShaderInfoLog, (unsigned shader, int size, int* length, char* text)) \
    X (void, GetShaderiv, (unsigned shader, unsigned name, int* value)) \
    X (const unsigned char*, GetString, (unsigned name)) \
    X (int, GetUniformLocation, (unsigned program, const char* name)) \
    X (void, LinkProgram, (unsigned program)) \
    X (void*, MapBufferRange, (unsigned target, std::ptrdiff_t offset, std::ptrdiff_t size, unsigned access)) \
    X (void, PixelStorei, (unsigned name, int value)) \
    X (void, ReadBuffer, (unsigned source)) \
    X (void, ReadPixels, (int x, int y, int width, int height, unsigned format, unsigned type, void* pixels)) \
    X (void, ShaderSource, (unsigned shader, int count, const char* const* texts, const int* lengths)) \
    X (void, TexParameteri, (unsigned target, unsigned name, int value)) \
    X (void, TexStorage2D, (unsigned target, int levels, unsigned format, int width, int height)) \
    X (void, TexStorage3D, (unsigned target, int levels, unsigned format, int width, int height, int depth)) \
    X (void, Uniform1f, (int location, float value)) \
    X (void, Uniform1i, (int location, int value)) \
    X (void, Uniform1iv, (int location, int count, const int* values)) \
    X (void, Uniform2f, (int location, float x, float y)) \
    X (void, Uniform2fv, (int location, int count, const float* values)) \
    X (void, Uniform3fv, (int location, int count, const float* values)) \
    X (void, Uniform4fv, (int location, int count, const float* values)) \
    X (void, UniformMatrix4fv, (int location, int count, unsigned char transpose, const float* values)) \
    X (unsigned char, UnmapBuffer, (unsigned target)) \
    X (void, UseProgram, (unsigned program)) \
    X (void, VertexAttribDivisor, (unsigned index, unsigned divisor)) \
    X (void, VertexAttribPointer, (unsigned index, int size, unsigned type, unsigned char normalised, int stride, const void* offset)) \
    X (void, Viewport, (int x, int y, int width, int height))

#define HVD_GL_DECLARE(result, name, parameters) inline result (__stdcall* name) parameters = nullptr;
HVD_GL_FUNCTIONS (HVD_GL_DECLARE)
#undef HVD_GL_DECLARE

enum : unsigned
{
    ARRAY_BUFFER = 0x8892, BGRA = 0x80E1, BLEND = 0x0BE2, CLAMP_TO_EDGE = 0x812F,
    COLOR_ATTACHMENT0 = 0x8CE0, COLOR_BUFFER_BIT = 0x4000, COMPILE_STATUS = 0x8B81, DEPTH_ATTACHMENT = 0x8D00,
    DEPTH_BUFFER_BIT = 0x0100, DEPTH_COMPONENT16 = 0x81A5, DEPTH_COMPONENT32F = 0x8CAC, DEPTH_TEST = 0x0B71, DST_ALPHA = 0x0304,
    ELEMENT_ARRAY_BUFFER = 0x8893,
    FLOAT = 0x1406, FRAGMENT_SHADER = 0x8B30, FRAMEBUFFER = 0x8D40, FRAMEBUFFER_COMPLETE = 0x8CD5, LEQUAL = 0x0203,
    LINEAR = 0x2601, LINK_STATUS = 0x8B82, MAP_READ_BIT = 0x0001, NEAREST = 0x2600, NONE = 0, ONE = 1,
    PACK_ALIGNMENT = 0x0D05, PIXEL_PACK_BUFFER = 0x88EB, RENDERER = 0x1F01, RGBA16F = 0x881A, RGBA32F = 0x8814, RGBA8 = 0x8058,
    STATIC_DRAW = 0x88E4, STREAM_DRAW = 0x88E0, STREAM_READ = 0x88E1, TEXTURE0 = 0x84C0, TEXTURE_2D = 0x0DE1, TEXTURE_2D_ARRAY = 0x8C1A,
    TEXTURE_MAG_FILTER = 0x2800, TEXTURE_MIN_FILTER = 0x2801, TEXTURE_WRAP_S = 0x2802, TEXTURE_WRAP_T = 0x2803,
    TRIANGLES = 0x0004, UNSIGNED_BYTE = 0x1401, UNSIGNED_INT = 0x1405, VERSION = 0x1F02, VERTEX_SHADER = 0x8B31
};

} // namespace gl
