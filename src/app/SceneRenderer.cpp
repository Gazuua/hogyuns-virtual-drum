#include "SceneRenderer.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <future>
#include <map>
#include <vector>

#include "OffscreenGl.h"
#include "SceneShaders.h"

namespace
{

using hvd::Matrix;
using hvd::Vec3;

constexpr double pi = 3.14159265358979323846;
constexpr int numLights = 6;
constexpr int numBaked = numLights + 2;         // 나머지 빛 한 장, 조명마다 한 장, 불기둥의 빛 한 장
constexpr int numGlows = 5;
constexpr int shadowSize = 2048, smallShadowSize = 1024;
constexpr double lightNear = 1.0, lightFar = 12.0;
constexpr double nearest = 0.08, farthest = 60.0;                // 보이는 거리
constexpr int numFigures = 2 * hvd::CrowdMeshes::numShapes;

/** 무대 조명. 자리, 겨눈 곳, 색, 세기, 퍼지는 각도의 절반(도), 조명의 크기(클수록 그림자가 부드럽다). */
struct StageLight
{
    Vec3 position, target, colour;
    double strength, halfAngle, size;
};

constexpr std::array<StageLight, numLights> stageLights { {
    { { -1.5, 4.1, -3.1 },  { -0.05, 0.6, -0.15 }, { 1.0, 0.84, 0.64 },  37, 24, 0.13 },
    { { 2.5, 3.9, -2.7 },   { 0.45, 0.7, -0.2 },   { 1.0, 0.58, 0.25 },  38, 24, 0.13 },
    { { -2.9, 3.5, 1.3 },   { -0.1, 0.6, -0.3 },   { 0.66, 0.80, 1.0 },  20, 26, 0.20 },
    { { 1.1, 2.75, 3.3 },   { 0.15, 0.45, -0.25 }, { 1.0, 0.90, 0.80 },  30, 24, 0.22 },
    { { 0.2, 3.5, -4.9 },   { 0.1, 0.8, -0.4 },    { 1.0, 0.36, 0.14 },  58, 20, 0.12 },
    { { -4.2, 2.6, -1.6 },  { -0.3, 0.7, -0.3 },   { 1.0, 0.44, 0.16 },  30, 20, 0.12 },
} };

/** 보는 자리. */
struct Camera
{
    Vec3 eye { 0.02, 1.52, 1.10 }, target { 0.12, 0.92, -0.28 };
    double tanX = 1.0, tanY = 1.0;              // 화면 절반의 탄젠트
    double aperture = 0.0045, focus = 1.4;      // 초점이 맞는 거리와 렌즈의 크기 (뒤쪽 객석이 흐려진다)
};

/** 드럼 세트와 밴드의 머리까지 들어오게. 세로 그림은 드럼 세트를 아래에 꽉 차게 두고 위에 무대가 더 보인다. */
Camera cameraFor (int width, int height)
{
    const auto aspect = static_cast<double> (width) / height;
    Camera camera;
    auto kitX = 1.13, kitY = 0.585;     // 화면에 담을 폭과 높이 (탄젠트)

    if (aspect < 1.0)
    {
        camera.eye = { 0.04, 1.54, 1.12 };
        camera.target = { 0.175, 1.22, -0.28 };
        kitX = 0.885;
        kitY = 0.75;
    }

    camera.tanX = std::max (kitX, kitY * aspect);
    camera.tanY = camera.tanX / aspect;
    return camera;
}

/** 겹쳐 그릴 때 자리를 고르게 흩뜨리는 수열. */
double spread (int index, int base) noexcept
{
    auto fraction = 1.0, result = 0.0;

    for (; index > 0; index /= base)
    {
        fraction /= base;
        result += fraction * (index % base);
    }

    return result;
}

//==============================================================================
struct Mesh
{
    unsigned array = 0;
    int numIndices = 0;
};

/** 같은 모양을 여럿 놓는 것의 하나: 놓을 자리와 색 (w가 1이면 스스로 빛난다). */
struct Instance
{
    Matrix model;
    std::array<float, 4> colour;
};

class Program
{
public:
    std::string build (const char* name, const std::string& vertex, const std::string& fragment)
    {
        id = gl::CreateProgram();

        for (const auto& [type, source] : { std::pair { gl::VERTEX_SHADER, &vertex }, std::pair { gl::FRAGMENT_SHADER, &fragment } })
        {
            const auto shader = gl::CreateShader (type);
            const auto* text = source->c_str();
            gl::ShaderSource (shader, 1, &text, nullptr);
            gl::CompileShader (shader);
            auto ok = 0;
            gl::GetShaderiv (shader, gl::COMPILE_STATUS, &ok);

            if (ok == 0)
            {
                std::array<char, 1024> log {};
                gl::GetShaderInfoLog (shader, static_cast<int> (log.size()) - 1, nullptr, log.data());
                gl::DeleteShader (shader);
                return std::string ("shader ") + name + ": " + log.data();
            }

            gl::AttachShader (id, shader);
            gl::DeleteShader (shader);    // 프로그램이 갖고 있는 동안은 남아 있다
        }

        gl::LinkProgram (id);
        auto ok = 0;
        gl::GetProgramiv (id, gl::LINK_STATUS, &ok);

        if (ok == 0)
        {
            std::array<char, 1024> log {};
            gl::GetProgramInfoLog (id, static_cast<int> (log.size()) - 1, nullptr, log.data());
            return std::string ("shader ") + name + ": " + log.data();
        }

        return {};
    }

    void use() const                                                    { gl::UseProgram (id); }
    void set (const char* name, int value)                              { gl::Uniform1i (find (name), value); }
    void set (const char* name, float value)                            { gl::Uniform1f (find (name), value); }
    void set (const char* name, float x, float y)                       { gl::Uniform2f (find (name), x, y); }
    void set (const char* name, Vec3 v)                                 { gl::Uniform3fv (find (name), 1, std::array { static_cast<float> (v.x), static_cast<float> (v.y), static_cast<float> (v.z) }.data()); }
    void set (const char* name, const Matrix& m)                        { gl::UniformMatrix4fv (find (name), 1, 0, m.data()); }
    void setInts (const char* name, const std::vector<int>& v)          { gl::Uniform1iv (find (name), static_cast<int> (v.size()), v.data()); }
    void set2 (const char* name, const std::vector<float>& v)           { gl::Uniform2fv (find (name), static_cast<int> (v.size() / 2), v.data()); }
    void set3 (const char* name, const std::vector<float>& v)           { gl::Uniform3fv (find (name), static_cast<int> (v.size() / 3), v.data()); }
    void set4 (const char* name, const std::vector<float>& v)           { gl::Uniform4fv (find (name), static_cast<int> (v.size() / 4), v.data()); }
    void setMatrices (const char* name, const std::vector<float>& v)    { gl::UniformMatrix4fv (find (name), static_cast<int> (v.size() / 16), 0, v.data()); }

    /** 그림을 읽는 자리(unit)에 걸고 셰이더에 알린다. */
    void bind (const char* name, int unit, unsigned kind, unsigned texture)
    {
        gl::ActiveTexture (gl::TEXTURE0 + static_cast<unsigned> (unit));
        gl::BindTexture (kind, texture);
        set (name, unit);
    }

    unsigned id = 0;

    int find (const char* name)
    {
        const auto found = locations.find (name);
        return found != locations.end() ? found->second : locations.emplace (name, gl::GetUniformLocation (id, name)).first->second;
    }

private:
    std::map<std::string, int, std::less<>> locations;
};

void append (std::vector<float>& target, std::initializer_list<double> values)
{
    for (const auto value : values)
        target.push_back (static_cast<float> (value));
}

void append (std::vector<float>& target, Vec3 v)    { append (target, { v.x, v.y, v.z }); }

} // namespace

//==============================================================================
struct SceneRenderer::Impl
{
    Impl (const hvd::DrumScene& sceneToDraw, const StageCast& castToDraw) : scene (sceneToDraw), cast (castToDraw) {}

    ~Impl()
    {
        if (gl::DeleteTextures == nullptr || ! opened)
            return;    // 맥락이 없으면 지울 것도 없다

        for (const auto* program : { &depth, &fixedParts, &restingCymbals, &movingParts, &overlay, &relight, &addEight, &addOne, &shrink, &develop, &people, &peopleDepth, &crowd, &beams, &mirror })
            gl::DeleteProgram (program->id);

        gl::DeleteTextures (static_cast<int> (textures.size()), textures.data());
        gl::DeleteFramebuffers (static_cast<int> (framebuffers.size()), framebuffers.data());
        gl::DeleteBuffers (static_cast<int> (buffers.size()), buffers.data());
        gl::DeleteVertexArrays (static_cast<int> (arrays.size()), arrays.data());
    }

    //==============================================================================
    // 만들기
    /** 삼각형 목록을 올린다. 똑같은 꼭짓점은 하나만 두고 번호로 잇는다: 그래픽 카드가 꼭짓점을 셈하는 일이 몇 분의 하나로 준다. */
    Mesh upload (const std::vector<float>& data, int floatsPerVertex)
    {
        const auto stride = static_cast<std::size_t> (floatsPerVertex), count = data.size() / stride;
        const auto sameAs = [&] (std::size_t a, std::size_t b) { return std::memcmp (data.data() + a * stride, data.data() + b * stride, stride * sizeof (float)) == 0; };
        std::vector<unsigned> indices (count), firstOf, slots (std::bit_ceil (count * 2 + 1), ~0u);
        std::vector<float> vertices;

        for (std::size_t i = 0; i < count; ++i)
        {
            auto hash = 14695981039346656037ull;

            for (std::size_t k = 0; k < stride; ++k)
                hash = (hash ^ std::bit_cast<std::uint32_t> (data[i * stride + k])) * 1099511628211ull;

            auto slot = static_cast<std::size_t> (hash ^ (hash >> 29)) & (slots.size() - 1);

            while (slots[slot] != ~0u && ! sameAs (firstOf[slots[slot]], i))
                slot = (slot + 1) & (slots.size() - 1);

            if (slots[slot] == ~0u)
            {
                slots[slot] = static_cast<unsigned> (firstOf.size());
                firstOf.push_back (static_cast<unsigned> (i));
                vertices.insert (vertices.end(), data.begin() + static_cast<std::ptrdiff_t> (i * stride), data.begin() + static_cast<std::ptrdiff_t> ((i + 1) * stride));
            }

            indices[i] = slots[slot];
        }

        Mesh mesh;
        mesh.numIndices = static_cast<int> (count);
        mesh.array = newArray();

        const auto fill = [this] (unsigned kind, const auto& values)
        {
            auto buffer = 0u;
            gl::GenBuffers (1, &buffer);
            buffers.push_back (buffer);
            gl::BindBuffer (kind, buffer);
            gl::BufferData (kind, static_cast<std::ptrdiff_t> (values.size() * sizeof (values[0])), values.data(), gl::STATIC_DRAW);
        };

        fill (gl::ELEMENT_ARRAY_BUFFER, indices);
        fill (gl::ARRAY_BUFFER, vertices);
        return mesh;
    }

    Mesh upload (const hvd::SceneMesh& source)
    {
        const auto mesh = upload (source.data, hvd::SceneMesh::floatsPerVertex);

        // 자리, 법선, 접선, 물건 안의 자리, 재질과 번호
        addAttributes (0, { 3, 3, 3, 3, 2 }, hvd::SceneMesh::floatsPerVertex * static_cast<int> (sizeof (float)), 0);
        return mesh;
    }

    /** 뼈대가 있는 메시. instances를 주면 거기 담긴 자리마다 하나씩 놓는다. */
    Mesh upload (const hvd::SkinnedMesh& source, unsigned instances = 0)
    {
        const auto mesh = upload (source.data, hvd::SkinnedMesh::floatsPerVertex);
        addAttributes (0, { 3, 3, 3, 3, 2, instances == 0 ? 3 : 0 }, hvd::SkinnedMesh::floatsPerVertex * static_cast<int> (sizeof (float)), 0);

        if (instances != 0)
        {
            gl::BindBuffer (gl::ARRAY_BUFFER, instances);
            addAttributes (5, { 4, 4, 4, 4, 4 }, static_cast<int> (sizeof (Instance)), 1);
        }

        return mesh;
    }

    static void addAttributes (unsigned index, std::initializer_list<int> sizes, int stride, unsigned divisor)
    {
        std::size_t offset = 0;

        for (const auto size : sizes)
        {
            if (size == 0)
                continue;

            gl::EnableVertexAttribArray (index);
            gl::VertexAttribPointer (index, size, gl::FLOAT, 0, stride, reinterpret_cast<const void*> (offset));
            gl::VertexAttribDivisor (index++, divisor);
            offset += static_cast<std::size_t> (size) * sizeof (float);
        }
    }

    unsigned newArray()
    {
        auto array = 0u;
        gl::GenVertexArrays (1, &array);
        arrays.push_back (array);
        gl::BindVertexArray (array);
        return array;
    }

    unsigned newTexture (unsigned kind, unsigned filter)
    {
        auto texture = 0u;
        gl::GenTextures (1, &texture);
        textures.push_back (texture);
        gl::BindTexture (kind, texture);

        for (const auto name : { gl::TEXTURE_MIN_FILTER, gl::TEXTURE_MAG_FILTER })
            gl::TexParameteri (kind, name, static_cast<int> (filter));

        for (const auto name : { gl::TEXTURE_WRAP_S, gl::TEXTURE_WRAP_T })
            gl::TexParameteri (kind, name, static_cast<int> (gl::CLAMP_TO_EDGE));

        return texture;
    }

    unsigned newImage (int w, int h, unsigned format, bool smooth = false)
    {
        const auto texture = newTexture (gl::TEXTURE_2D, smooth ? gl::LINEAR : gl::NEAREST);
        gl::TexStorage2D (gl::TEXTURE_2D, 1, format, w, h);
        return texture;
    }

    void release (unsigned texture)
    {
        gl::DeleteTextures (1, &texture);
        std::erase (textures, texture);
    }

    unsigned newTarget (const std::vector<unsigned>& colours, unsigned depthBuffer = 0)
    {
        auto target = 0u;
        gl::GenFramebuffers (1, &target);
        framebuffers.push_back (target);
        gl::BindFramebuffer (gl::FRAMEBUFFER, target);
        std::vector<unsigned> attached;

        for (const auto colour : colours)
        {
            attached.push_back (gl::COLOR_ATTACHMENT0 + static_cast<unsigned> (attached.size()));
            gl::FramebufferTexture2D (gl::FRAMEBUFFER, attached.back(), gl::TEXTURE_2D, colour, 0);
        }

        gl::DrawBuffers (static_cast<int> (attached.size()), attached.data());

        if (depthBuffer != 0)
            gl::FramebufferTexture2D (gl::FRAMEBUFFER, gl::DEPTH_ATTACHMENT, gl::TEXTURE_2D, depthBuffer, 0);

        complete = complete && gl::CheckFramebufferStatus (gl::FRAMEBUFFER) == gl::FRAMEBUFFER_COMPLETE;
        return target;
    }

    struct ShadowMaps
    {
        unsigned texture = 0;
        std::vector<unsigned> targets;
        int size = 0;
    };

    ShadowMaps newShadowMaps (int size, int layers, unsigned format)
    {
        ShadowMaps maps;
        maps.size = size;
        maps.texture = newTexture (gl::TEXTURE_2D_ARRAY, gl::NEAREST);
        gl::TexStorage3D (gl::TEXTURE_2D_ARRAY, 1, format, size, size, layers);

        for (int i = 0; i < layers; ++i)
        {
            auto target = 0u;
            gl::GenFramebuffers (1, &target);
            framebuffers.push_back (target);
            gl::BindFramebuffer (gl::FRAMEBUFFER, target);
            gl::FramebufferTextureLayer (gl::FRAMEBUFFER, gl::DEPTH_ATTACHMENT, maps.texture, 0, i);
            const unsigned none = gl::NONE;
            gl::DrawBuffers (1, &none);
            gl::ReadBuffer (gl::NONE);
            complete = complete && gl::CheckFramebufferStatus (gl::FRAMEBUFFER) == gl::FRAMEBUFFER_COMPLETE;
            maps.targets.push_back (target);
        }

        return maps;
    }

    //==============================================================================
    // 겹쳐 그리기: k번째로 그릴 때 조명과 카메라의 자리
    struct Lights
    {
        std::vector<Matrix> each;
        std::vector<float> matrices, positions, directions;
    };

    static Lights lightsAt (int k)
    {
        Lights result;

        for (int i = 0; i < numLights; ++i)
        {
            const auto& light = stageLights[static_cast<std::size_t> (i)];
            const auto r = light.size * std::sqrt (spread (k + 1 + i * 17, 2)), angle = 6.2832 * spread (k + 1 + i * 17, 3);
            const auto position = hvd::makeFrame (light.position, light.target - light.position).at (r * std::cos (angle), 0, r * std::sin (angle));
            const auto direction = normalised (light.target - position);

            const auto back = direction * -1.0, x = normalised (cross ({ 0, 1, 0 }, back)), y = cross (back, x);
            const auto spreadAngle = std::tan ((light.halfAngle + 2.0) * pi / 180.0);
            const auto matrix = hvd::multiply (hvd::perspective (spreadAngle, spreadAngle, lightNear, lightFar), hvd::viewMatrix (position, x, y, back));

            result.each.push_back (matrix);
            result.matrices.insert (result.matrices.end(), matrix.begin(), matrix.end());
            append (result.positions, position);
            append (result.directions, direction);
        }

        return result;
    }

    struct View
    {
        Vec3 eye;
        Matrix matrix;
    };

    /** jitter가 없으면 렌즈의 한가운데에서 본 것. */
    View viewAt (int k, bool jitter = true) const
    {
        const auto back = normalised (camera.eye - camera.target), x = normalised (cross ({ 0, 1, 0 }, back)), y = cross (back, x);
        const auto amount = jitter ? 1.0 : 0.0;
        const auto shiftX = amount * (spread (k + 1, 2) - 0.5) * 2.0 / wide * 1.15;
        const auto shiftY = amount * (spread (k + 1, 3) - 0.5) * 2.0 / high * 1.15;
        const auto r = amount * camera.aperture * std::sqrt (spread (k + 1, 5)), angle = 6.2832 * spread (k + 1, 7);
        const auto dx = r * std::cos (angle), dy = r * std::sin (angle);

        const auto eye = camera.eye + x * dx + y * dy;
        return { eye, hvd::multiply (hvd::perspective (camera.tanX, camera.tanY, nearest, farthest, -dx / (camera.focus * camera.tanX) + shiftX,
                                                  -dy / (camera.focus * camera.tanY) + shiftY),
                                hvd::viewMatrix (eye, x, y, back)) };
    }

    //==============================================================================
    // 그리기
    static void draw (Program& program, const Mesh& mesh, const Matrix& model)
    {
        program.set ("model", model);
        gl::BindVertexArray (mesh.array);
        gl::DrawElements (gl::TRIANGLES, mesh.numIndices, gl::UNSIGNED_INT, nullptr);
    }

    /** 뼈대를 따라 휜 메시. */
    static void draw (Program& program, const Mesh& mesh, const hvd::BonePose& bones)
    {
        gl::UniformMatrix4fv (program.find ("bones"), static_cast<int> (bones.size()), 0, bones.front().data());
        gl::BindVertexArray (mesh.array);
        gl::DrawElements (gl::TRIANGLES, mesh.numIndices, gl::UNSIGNED_INT, nullptr);
    }

    void drawScreen() const
    {
        gl::BindVertexArray (screen);
        gl::DrawArrays (gl::TRIANGLES, 0, 3);
    }

    void clearTarget (unsigned target, int w, int h, unsigned mask) const
    {
        gl::BindFramebuffer (gl::FRAMEBUFFER, target);
        gl::Viewport (0, 0, w, h);
        gl::Clear (mask);
    }

    /** drawAll은 통째로 움직이는 것을, drawBent는 뼈대를 따라 휘는 것을 그린다. */
    template <typename DrawAll>
    void drawShadows (const ShadowMaps& maps, int firstLayer, const Lights& lights, DrawAll&& drawAll)
    {
        gl::Enable (gl::DEPTH_TEST);
        depth.use();

        for (int i = 0; i < numLights; ++i)
        {
            clearTarget (maps.targets[static_cast<std::size_t> (firstLayer + i)], maps.size, maps.size, gl::DEPTH_BUFFER_BIT);
            depth.set ("view", lights.each[static_cast<std::size_t> (i)]);
            drawAll (depth);
        }
    }

    void setLights (Program& program, const Lights& lights, const Vec3& eye, int pass) const
    {
        program.set3 ("lightPosition", lights.positions);
        program.set3 ("lightDirection", lights.directions);
        program.setMatrices ("lightMatrix", lights.matrices);
        program.set ("eye", eye);
        program.set ("pass", pass);
    }

    /** 방금 그린 한 겹을 쌓는다. */
    void accumulate (Program& program, unsigned target) const
    {
        gl::Disable (gl::DEPTH_TEST);
        gl::BindFramebuffer (gl::FRAMEBUFFER, target);
        gl::Enable (gl::BLEND);
        gl::BlendFunc (gl::ONE, gl::ONE);
        program.use();
        drawScreen();
        gl::Disable (gl::BLEND);
        gl::Enable (gl::DEPTH_TEST);
    }

    /** 바뀌지 않는 값들을 셰이더에 알린다. */
    void setUp (Program& program) const
    {
        std::vector<float> tops, axes, centres, normals, colours, cones;

        for (const auto& c : scene.cylinders)
        {
            append (tops, { c.top.x, c.top.y, c.top.z, c.radius });
            append (axes, { c.axis.x, c.axis.y, c.axis.z, c.depth });
        }

        for (const auto& d : scene.discs)
        {
            append (centres, { d.centre.x, d.centre.y, d.centre.z, d.radius });
            append (normals, { d.normal.x, d.normal.y, d.normal.z, static_cast<double> (d.object) });
        }

        for (const auto& light : stageLights)
        {
            append (colours, light.colour * light.strength);
            append (cones, { std::cos (light.halfAngle * 0.72 * pi / 180.0), std::cos (light.halfAngle * pi / 180.0) });
        }

        program.use();
        program.set4 ("cylinderTop", tops);
        program.set4 ("cylinderAxis", axes);
        program.set4 ("discCentre", centres);
        program.set4 ("discNormal", normals);
        program.set3 ("lightColour", colours);
        program.set2 ("lightCone", cones);
        program.set ("restView", viewAt (0, false).matrix);

        // 불기둥이 선 자리
        std::vector<float> places;

        for (const auto place : hvd::StageEffects::jetPlaces)
            places.insert (places.end(), { static_cast<float> (place), static_cast<float> (place * 3.7) });

        program.set2 ("jetPlace", places);
        program.set ("jetDepth", static_cast<float> (hvd::StageEffects::jetDepth));
    }

    //==============================================================================
    std::string open (const Settings& newSettings, const std::function<bool()>& shouldStop, const std::function<void (float)>& progress)
    {
        const auto began = std::chrono::steady_clock::now();
        const auto secondsSince = [] (std::chrono::steady_clock::time_point from)
        {
            return std::chrono::duration<double> (std::chrono::steady_clock::now() - from).count();
        };

        settings = newSettings;
        camera = cameraFor (settings.width, settings.height);

        // 카메라가 흔들려도 가장자리가 비지 않게 조금 넓게 그린다.
        const auto widened = [] (int size) { return static_cast<int> (std::ceil (size * (1.0 + hvd::StageEffects::nudgeRoom) / 2.0)) * 2; };
        wide = widened (settings.width);
        high = widened (settings.height);
        camera.tanX *= static_cast<double> (wide) / settings.width;
        camera.tanY *= static_cast<double> (high) / settings.height;

        if (auto failure = context.open(); ! failure.empty())
            return failure;

        opened = true;
        report = context.describe() + "\n";

        // 셰이더
        using sceneshaders::Lighting;
        const auto cylinders = static_cast<int> (scene.cylinders.size()), discs = static_cast<int> (scene.discs.size());
        using sceneshaders::Placing;
        const auto mesh = sceneshaders::meshVertex(), cover = sceneshaders::screenVertex();
        const auto bent = sceneshaders::meshVertex (Placing::skinned), many = sceneshaders::meshVertex (Placing::instanced);

        for (const auto& failure : { depth.build ("depth", mesh, sceneshaders::depthOnly()),
                                     fixedParts.build ("fixed", mesh, sceneshaders::surface (Lighting::fixedParts, cylinders, discs)),
                                     restingCymbals.build ("cymbals", mesh, sceneshaders::surface (Lighting::restingCymbals, cylinders, discs)),
                                     movingParts.build ("moving", mesh, sceneshaders::surface (Lighting::movingParts, cylinders, discs)),
                                     overlay.build ("overlay", mesh, sceneshaders::surface (Lighting::overlay, cylinders, discs)),
                                     relight.build ("relight", mesh, sceneshaders::relight()),
                                     people.build ("people", bent, sceneshaders::surface (Lighting::movingParts, cylinders, discs)),
                                     peopleDepth.build ("people depth", bent, sceneshaders::depthOnly()),
                                     crowd.build ("crowd", many, sceneshaders::crowd()),
                                     beams.build ("beams", cover, sceneshaders::beams (hvd::StageShow::numBeams)),
                                     mirror.build ("mirror", cover, sceneshaders::mirror (hvd::StageShow::numBeams, cylinders, discs)),
                                     addEight.build ("add eight", cover, sceneshaders::addEight()),
                                     addOne.build ("add", cover, sceneshaders::addOne()),
                                     shrink.build ("shrink", cover, sceneshaders::shrink()),
                                     develop.build ("develop", cover, sceneshaders::develop()) })
            if (! failure.empty())
                return failure;

        const auto compiled = secondsSince (began);

        // 메시
        screen = newArray();
        fixedMesh = upload (scene.fixed);
        stickMesh = upload (scene.stick);

        for (const auto& part : scene.parts)
        {
            partMeshes.push_back (upload (part.mesh));
            partShadows.push_back (part.shadowMesh.data.empty() ? partMeshes.back() : upload (part.shadowMesh));
        }

        for (const auto& performer : cast.performers)
            performerMeshes.push_back (upload (performer->mesh));

        for (auto& group : crowdGroups)
        {
            gl::GenBuffers (1, &group.buffer);
            buffers.push_back (group.buffer);
        }

        for (std::size_t i = 0; i < numFigures; ++i)
            crowdGroups[i].mesh = upload (cast.crowd->figures[i], crowdGroups[i].buffer);

        crowdGroups[numFigures].mesh = upload (cast.crowd->arm, crowdGroups[numFigures].buffer);
        crowdGroups[numFigures + 1].mesh = upload (cast.crowd->stick, crowdGroups[numFigures + 1].buffer);
        crowdGroups[numFigures + 2].mesh = upload (cast.crowd->lamp, crowdGroups[numFigures + 2].buffer);
        crowdGroups.back().mesh = upload (hvd::Confetti::makeSheet(), crowdGroups.back().buffer);

        for (auto* program : { &fixedParts, &restingCymbals, &movingParts, &overlay, &people, &mirror })
            setUp (*program);

        // 그릴 자리
        const auto w = wide, h = high;
        gl::ClearColor (0, 0, 0, 0);
        gl::DepthFunc (gl::LEQUAL);

        depthImage = newImage (w, h, gl::DEPTH_COMPONENT32F);
        layer = newImage (w, h, gl::RGBA16F);
        layerTarget = newTarget ({ layer }, depthImage);
        sum = newImage (w, h, gl::RGBA16F, true);
        sumTarget = newTarget ({ sum });
        overlayTarget = newTarget ({ sum }, depthImage);
        result = newImage (settings.width, settings.height, gl::RGBA8);
        resultTarget = newTarget ({ result });

        for (auto& image : baked)
            image = newImage (w, h, gl::RGBA16F);

        const auto bakedTarget = newTarget ({ baked.begin(), baked.end() });

        for (std::size_t i = 0; i < restGlow.size(); ++i)
        {
            restGlow[i] = newImage (w, h, gl::RGBA32F, true);
            restGlowTargets[i] = newTarget ({ restGlow[i] });
        }

        movingShadow = newShadowMaps (shadowSize, numLights, gl::DEPTH_COMPONENT32F);
        fixedShadowSets = newShadowMaps (smallShadowSize, numLights * settings.framePasses, gl::DEPTH_COMPONENT16);

        for (int i = 0, lastW = w, lastH = h; i < numGlows; ++i)
        {
            const auto by = i > 1 ? 4 : 2;
            auto& glow = glows[static_cast<std::size_t> (i)];
            glow = { 0, 0, std::max (4, lastW / by), std::max (4, lastH / by), lastW, lastH };
            glow.image = newImage (glow.width, glow.height, gl::RGBA16F, true);
            glow.target = newTarget ({ glow.image });
            lastW = glow.width;
            lastH = glow.height;
        }

        for (auto& pack : packs)
        {
            gl::GenBuffers (1, &pack);
            buffers.push_back (pack);
            gl::BindBuffer (gl::PIXEL_PACK_BUFFER, pack);
            gl::BufferData (gl::PIXEL_PACK_BUFFER, static_cast<std::ptrdiff_t> (settings.width) * settings.height * 4, nullptr, gl::STREAM_READ);
        }

        gl::BindBuffer (gl::PIXEL_PACK_BUFFER, 0);

        // 미리 그리기
        std::vector<unsigned> fresh, piled;

        for (int i = 0; i < numBaked; ++i)
        {
            fresh.push_back (newImage (w, h, gl::RGBA16F));
            piled.push_back (newImage (w, h, gl::RGBA32F));
        }

        const auto freshTarget = newTarget (fresh, depthImage), piledTarget = newTarget (piled);
        const auto fixedShadow = newShadowMaps (shadowSize, numLights, gl::DEPTH_COMPONENT32F);

        if (gl::GetError() != 0 || ! complete)
            return "그래픽 카드의 메모리가 모자랍니다";

        const auto bakeBegan = std::chrono::steady_clock::now();
        const auto total = static_cast<float> (settings.fixedPasses + 2 * settings.cymbalPasses / 4);
        const auto drawFixed = [this] (Program& program) { draw (program, fixedMesh, hvd::identityMatrix); };

        // 1. 안 움직이는 것: 조명마다 한 장, 나머지 빛 한 장
        clearTarget (piledTarget, w, h, gl::COLOR_BUFFER_BIT);

        for (int k = 0; k < settings.fixedPasses; ++k)
        {
            const auto lights = lightsAt (k);
            const auto view = viewAt (k);
            drawShadows (fixedShadow, 0, lights, drawFixed);

            clearTarget (freshTarget, w, h, gl::DEPTH_BUFFER_BIT | gl::COLOR_BUFFER_BIT);
            gl::ColorMask (0, 0, 0, 0);
            depth.use();
            depth.set ("view", view.matrix);
            drawFixed (depth);
            gl::ColorMask (1, 1, 1, 1);

            fixedParts.use();
            fixedParts.set ("view", view.matrix);
            setLights (fixedParts, lights, view.eye, k);
            fixedParts.bind ("fixedShadow", 8, gl::TEXTURE_2D_ARRAY, fixedShadow.texture);
            fixedParts.bind ("movingShadow", 9, gl::TEXTURE_2D_ARRAY, movingShadow.texture);
            drawFixed (fixedParts);

            addEight.use();
            addEight.set ("scale", 1.0f);
            bindAll (addEight, "source", fresh);
            accumulate (addEight, piledTarget);

            if (! breathe (k, 8, shouldStop))
                return {};

            progress (static_cast<float> (k) / total);
        }

        // 쌓은 것의 평균을 가벼운 그림에 옮긴다. 프레임마다 여러 번 읽는다.
        gl::Disable (gl::DEPTH_TEST);
        clearTarget (bakedTarget, w, h, gl::COLOR_BUFFER_BIT);
        addEight.use();
        addEight.set ("scale", 1.0f / static_cast<float> (settings.fixedPasses));
        bindAll (addEight, "source", piled);
        drawScreen();
        gl::Enable (gl::DEPTH_TEST);

        for (const auto& images : { fresh, piled })
            for (const auto image : images)
                release (image);

        // 2. 가만히 있는 심벌이 되비치는 빛. 서로 가리는 심벌이 있어 두 장에 나눈다.
        const auto restView = viewAt (0, false);

        for (int which = 0; which < static_cast<int> (restGlow.size()); ++which)
        {
            clearTarget (restGlowTargets[static_cast<std::size_t> (which)], w, h, gl::COLOR_BUFFER_BIT);

            for (int k = 0; k < settings.cymbalPasses; ++k)
            {
                const auto fresh4 = k % 4 == 0;    // 그림자는 네 번에 한 번만 다시 그린다
                const auto lights = lightsAt (k);

                if (fresh4)
                    drawShadows (fixedShadow, 0, lights, drawFixed);

                clearTarget (layerTarget, w, h, gl::DEPTH_BUFFER_BIT | gl::COLOR_BUFFER_BIT);
                restingCymbals.use();
                restingCymbals.set ("view", restView.matrix);

                if (fresh4)
                    setLights (restingCymbals, lights, restView.eye, k);

                restingCymbals.set ("pass", k);
                restingCymbals.bind ("fixedShadow", 8, gl::TEXTURE_2D_ARRAY, fixedShadow.texture);
                restingCymbals.bind ("movingShadow", 9, gl::TEXTURE_2D_ARRAY, movingShadow.texture);

                for (std::size_t i = 0; i < partMeshes.size(); ++i)
                    if (scene.parts[i].bakedLayer == which)
                        draw (restingCymbals, partMeshes[i], hvd::identityMatrix);

                addOne.use();
                addOne.bind ("source", 0, gl::TEXTURE_2D, layer);
                accumulate (addOne, restGlowTargets[static_cast<std::size_t> (which)]);

                if (! breathe (k, 16, shouldStop))
                    return {};

                progress ((static_cast<float> (settings.fixedPasses) + static_cast<float> (which * settings.cymbalPasses + k) / 4.0f) / total);
            }
        }

        release (fixedShadow.texture);

        // 3. 프레임을 겹쳐 그릴 때마다 쓸, 안 움직이는 것의 그림자
        for (int k = 0; k < settings.framePasses; ++k)
        {
            passLights.push_back (lightsAt (k));
            passViews.push_back (viewAt (k));
            drawShadows (fixedShadowSets, k * numLights, passLights.back(), drawFixed);
        }

        gl::Finish();
        progress (1.0f);

        if (const auto error = gl::GetError(); error != 0)
            return "OpenGL error " + std::to_string (error);

        std::array<char, 160> text {};
        std::snprintf (text.data(), text.size(), "%d x %d, %d fixed triangles, shaders %.1f s, fixed parts %.1f s\n",
                       settings.width, settings.height, (fixedMesh.numIndices + 2 * stickMesh.numIndices) / 3, compiled, secondsSince (bakeBegan));
        report += text.data();
        return {};
    }

    /** 몇 번에 한 번 그래픽 카드를 기다리고, 그만둘지 묻는다. 그만두면 false. */
    bool breathe (int k, int every, const std::function<bool()>& shouldStop)
    {
        if (k % every != every - 1)
        {
            gl::Flush();
            return true;
        }

        gl::Finish();
        context.pumpMessages();
        return ! shouldStop();
    }

    template <typename Images>
    static void bindAll (Program& program, const char* name, const Images& images)
    {
        std::vector<int> units;

        for (const auto image : images)
        {
            const auto unit = static_cast<int> (units.size());
            gl::ActiveTexture (gl::TEXTURE0 + static_cast<unsigned> (unit));
            gl::BindTexture (gl::TEXTURE_2D, image);
            units.push_back (unit);
        }

        program.setInts (name, units);
    }

    //==============================================================================
    /** 관객, 응원봉, 객석 뒤의 전구를 놓을 자리. */
    void placeCrowd (const hvd::StageShow& show, const hvd::StageShow::Look& look, double seconds)
    {
        const auto beat = show.beatAt (seconds), energy = show.energyAt (seconds);

        for (auto& group : crowdGroups)
            group.instances.clear();

        const auto colourOf = [] (Vec3 c, float glowing) { return std::array { static_cast<float> (c.x), static_cast<float> (c.y), static_cast<float> (c.z), glowing }; };
        auto index = 0;

        for (const auto& fan : show.getFans())
        {
            // 옷은 어두운 몇 가지 색을 돌려 입는다.
            static constexpr std::array<Vec3, 6> clothes { { { 0.05, 0.05, 0.06 }, { 0.20, 0.19, 0.18 }, { 0.14, 0.03, 0.04 }, { 0.03, 0.05, 0.13 }, { 0.09, 0.08, 0.07 }, { 0.26, 0.24, 0.20 } } };
            const auto cloth = clothes[static_cast<std::size_t> (index++ * 7 % 6)];

            // 화면 밖의 사람은 건너뛴다.
            const auto away = camera.eye.z - fan.place.z;

            if (std::abs (fan.place.x - camera.eye.x) > away * camera.tanX * 1.08 + 0.5)
                continue;

            const auto pose = show.fanAt (fan, beat, energy);
            crowdGroups[static_cast<std::size_t> (fan.figure + (fan.row < 4 ? 0 : hvd::CrowdMeshes::numShapes))].instances.push_back ({ pose.body, colourOf (cloth, 0.0f) });

            for (const auto side : { 0, 1 })
                if ((fan.arms & (1 << side)) != 0)
                {
                    crowdGroups[numFigures].instances.push_back ({ pose.arms[static_cast<std::size_t> (side)], colourOf (cloth, 0.0f) });

                    if (fan.stick >= 0 && (side == 1 || fan.arms == 1))
                        crowdGroups[numFigures + 1].instances.push_back ({ pose.arms[static_cast<std::size_t> (side)], colourOf (show.stickColour (fan, seconds), 1.0f) });
                }
        }

        for (int i = 0; i < hvd::StageShow::numLamps; ++i)
            for (const auto a : { -1.0, 1.0 })
                for (const auto b : { -1.0, 1.0 })
                {
                    const Vec3 place { (i - (hvd::StageShow::numLamps - 1) * 0.5) * 2.9 + a * 0.13, 2.15 + 0.16 * (i % 2) + b * 0.13, -14.2 };
                    crowdGroups[numFigures + 2].instances.push_back ({ hvd::matrixOf ({ 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, place), colourOf (look.lamps[static_cast<std::size_t> (i)], 1.0f) });
                }
    }

    /** 꽃가루의 은박에 되비치는 조명 셋의 색. */
    static std::vector<float> paperBacks (const hvd::StageShow::Look& look)
    {
        std::vector<float> colours;

        for (const auto colour : { look.rims[0] * 0.012, look.rims[1] * 0.012, look.lights[0] * 2.2 })
            append (colours, colour);

        return colours;
    }

    void placeConfetti (const hvd::Confetti& confetti, double seconds)
    {
        auto& group = crowdGroups.back();
        group.instances.clear();
        confetti.piecesAt (seconds, pieces);

        // 넷째 값이 0과 1 사이면 셰이더가 종이로 칠한다.
        for (const auto& piece : pieces)
            group.instances.push_back ({ piece.place, { static_cast<float> (piece.colour.x), static_cast<float> (piece.colour.y), static_cast<float> (piece.colour.z), 0.35f } });
    }

    void drawCrowd (const View& view, const hvd::StageShow::Look& look)
    {
        crowd.use();
        crowd.set ("view", view.matrix);
        crowd.set ("eye", view.eye);
        crowd.set ("hazeGain", look.haze);
        crowd.set ("skyGain", look.sky);
        crowd.set ("paperLight", look.ambient * 0.55 + look.fill * 0.20);
        crowd.set3 ("paperBack", paperBacks (look));
        crowd.set ("wash", look.fill * 0.060 + (look.rims[0] + look.rims[1]) * 0.0010);
        crowd.bind ("baked", 0, gl::TEXTURE_2D, baked[0]);

        for (const auto& group : crowdGroups)
        {
            if (group.instances.empty())
                continue;

            gl::BindBuffer (gl::ARRAY_BUFFER, group.buffer);
            gl::BufferData (gl::ARRAY_BUFFER, static_cast<std::ptrdiff_t> (group.instances.size() * sizeof (Instance)), group.instances.data(), gl::STREAM_DRAW);
            gl::BindVertexArray (group.mesh.array);
            gl::DrawElementsInstanced (gl::TRIANGLES, group.mesh.numIndices, gl::UNSIGNED_INT, nullptr, static_cast<int> (group.instances.size()));
        }
    }

    void begin (const hvd::DrummerMotion& motion, const hvd::StageShow& show, const hvd::Confetti& confetti, double seconds)
    {
        const auto w = wide, h = high, passes = settings.framePasses;
        const auto shutter = 0.5 / settings.framesPerSecond;    // 프레임의 절반 동안 열려 있다
        clearTarget (sumTarget, w, h, gl::COLOR_BUFFER_BIT);

        // 조명은 한 프레임 동안 그대로 둔다.
        const auto look = show.lookAt (seconds);
        const auto fire = static_cast<float> (show.getEffects().fireAt (seconds));
        std::vector<float> gains, colours, standing;

        for (std::size_t i = 0; i < stageLights.size(); ++i)
        {
            const auto& light = stageLights[i];
            const auto gain = look.lights[i];
            append (gains, gain);
            append (colours, { light.colour.x * light.strength * gain.x, light.colour.y * light.strength * gain.y, light.colour.z * light.strength * gain.z });
        }

        for (auto* program : { &movingParts, &overlay, &people })
        {
            program->use();
            program->set3 ("lightColour", colours);
            program->set ("ambientGain", look.ambient);
            program->set ("fire", fire);
        }

        people.set3 ("showPosition", { -3.8f, 4.4f, -8.2f, 3.8f, 4.4f, -8.2f, 0.0f, 3.9f, 1.6f });
        std::vector<float> showColours;

        for (const auto colour : { look.rims[0], look.rims[1], look.fill })
            append (showColours, colour);

        people.set3 ("showColour", showColours);
        people.set ("backGlow", look.sky);

        for (const auto& performer : cast.performers)
            append (standing, performer->getPlace());

        relight.use();
        relight.set3 ("lightGain", gains);
        relight.set ("ambientGain", look.ambient);
        relight.set ("hazeGain", look.haze);
        relight.set ("skyGain", look.sky);
        relight.set ("fire", fire);
        relight.set3 ("standing", standing);
        std::vector<float> pools;

        for (const auto colour : { look.rims[0] + look.rims[1], look.rims[0], look.rims[1] })
            append (pools, colour * (colour.x + colour.y + colour.z > 0.0 ? 0.045 : 0.0));

        relight.set3 ("pool", pools);

        for (int k = 0; k < passes; ++k)
        {
            const auto now = seconds + ((k * 7 % passes + 0.5) / passes - 0.5) * shutter;
            const auto pose = motion.poseAt (now);
            const auto& lights = passLights[static_cast<std::size_t> (k)];
            const auto& view = passViews[static_cast<std::size_t> (k)];
            std::vector<hvd::BonePose> band;

            for (const auto& performer : cast.performers)
                band.push_back (performer->poseAt (show.beatAt (now), show.energyAt (now)));

            const auto drawBand = [&] (Program& program)
            {
                for (std::size_t i = 0; i < performerMeshes.size(); ++i)
                    draw (program, performerMeshes[i], band[i]);
            };

            drawShadows (movingShadow, 0, lights, [&] (Program& program)
            {
                for (std::size_t i = 0; i < partShadows.size(); ++i)
                    draw (program, partShadows[i], pose.parts[i]);

                for (const auto& stick : pose.sticks)
                    draw (program, stickMesh, stick);
            });

            clearTarget (layerTarget, w, h, gl::DEPTH_BUFFER_BIT | gl::COLOR_BUFFER_BIT);

            // 깊이부터 모두 그려 두어 보이는 면만 칠한다. 드럼에 가린 바닥이나 심벌의 밑면은 셈하지 않는다.
            gl::ColorMask (0, 0, 0, 0);
            depth.use();
            depth.set ("view", view.matrix);
            draw (depth, fixedMesh, hvd::identityMatrix);

            for (std::size_t i = 0; i < partMeshes.size(); ++i)
                draw (depth, partMeshes[i], pose.parts[i]);

            peopleDepth.use();
            peopleDepth.set ("view", view.matrix);
            drawBand (peopleDepth);
            gl::ColorMask (1, 1, 1, 1);

            relight.use();
            relight.set ("view", view.matrix);
            relight.set ("eye", view.eye);
            relight.setMatrices ("lightMatrix", lights.matrices);
            bindAll (relight, "baked", baked);
            relight.bind ("movingShadow", 9, gl::TEXTURE_2D_ARRAY, movingShadow.texture);
            draw (relight, fixedMesh, hvd::identityMatrix);

            for (auto* program : { &movingParts, &overlay, &people })
            {
                program->use();
                program->set ("view", view.matrix);
                setLights (*program, lights, view.eye, k);
                program->set ("shadowSet", k);
                program->bind ("fixedShadow", 8, gl::TEXTURE_2D_ARRAY, fixedShadowSets.texture);
                program->bind ("movingShadow", 9, gl::TEXTURE_2D_ARRAY, movingShadow.texture);
                program->bind ("restGlow", 10, gl::TEXTURE_2D, restGlow[0]);
            }

            people.set ("onStage", 1);
            drawBand (people);

            movingParts.use();

            for (std::size_t i = 0; i < partMeshes.size(); ++i)
            {
                const auto& part = scene.parts[i];
                const auto glowing = part.bakedLayer >= 0;
                movingParts.set4 ("pivot", { static_cast<float> (part.pivot.x), static_cast<float> (part.pivot.y), static_cast<float> (part.pivot.z), glowing ? 1.0f : 0.0f });
                movingParts.bind ("restGlow", 10, gl::TEXTURE_2D, restGlow[static_cast<std::size_t> (std::max (0, part.bakedLayer))]);
                draw (movingParts, partMeshes[i], pose.parts[i]);
            }

            placeCrowd (show, look, now);
            placeConfetti (confetti, now);
            drawCrowd (view, look);

            addOne.use();
            addOne.bind ("source", 0, gl::TEXTURE_2D, layer);
            accumulate (addOne, sumTarget);
            drawSticks (motion, seconds, shutter, k);
        }

        drawGlows (look, show.getEffects().jetsAt (seconds), seconds, stickGlowOf (show, seconds));

        // 번지는 빛
        gl::Disable (gl::DEPTH_TEST);
        shrink.use();
        auto source = sum;

        for (std::size_t i = 0; i < glows.size(); ++i)
        {
            const auto& glow = glows[i];
            const auto reach = i > 0 ? 1.5f : 1.0f;
            gl::BindFramebuffer (gl::FRAMEBUFFER, glow.target);
            gl::Viewport (0, 0, glow.width, glow.height);
            shrink.bind ("source", 0, gl::TEXTURE_2D, source);
            shrink.set ("scale", i > 0 ? 1.0f : 1.0f / static_cast<float> (passes));
            shrink.set ("texel", reach / static_cast<float> (glow.sourceWidth), reach / static_cast<float> (glow.sourceHeight));
            drawScreen();
            source = glow.image;
        }

        gl::BindFramebuffer (gl::FRAMEBUFFER, resultTarget);
        gl::Viewport (0, 0, settings.width, settings.height);
        develop.use();
        bindAll (develop, "glow", std::array { glows[0].image, glows[1].image, glows[2].image, glows[3].image, glows[4].image });
        develop.bind ("source", 5, gl::TEXTURE_2D, sum);
        develop.set ("scale", 1.0f / static_cast<float> (passes));
        develop.set ("exposure", 0.86f);

        const auto nudge = show.getEffects().nudgeAt (seconds);
        develop.set ("room", static_cast<float> (wide) / static_cast<float> (settings.width), static_cast<float> (high) / static_cast<float> (settings.height));
        develop.set4 ("nudge", { static_cast<float> (nudge.x), static_cast<float> (nudge.y), static_cast<float> (nudge.roll), static_cast<float> (1.0 + nudge.zoom) });
        drawScreen();

        // 화소는 뒤에서 옮겨 두게 하고 기다리지 않는다.
        gl::BindBuffer (gl::PIXEL_PACK_BUFFER, packs[static_cast<std::size_t> (nextPack)]);
        gl::PixelStorei (gl::PACK_ALIGNMENT, 4);
        gl::ReadPixels (0, 0, settings.width, settings.height, gl::BGRA, gl::UNSIGNED_BYTE, nullptr);
        gl::BindBuffer (gl::PIXEL_PACK_BUFFER, 0);
        gl::Flush();
        nextPack = (nextPack + 1) % static_cast<int> (packs.size());
        ++waiting;
    }

    /** 스틱을 방금 쌓은 k번째 겹 위에 얹는다. 한 겹이 맡은 시간을 더 잘게 나눠, 빨리 휘두를 때도 계단 없이 번진다. */
    void drawSticks (const hvd::DrummerMotion& motion, double seconds, double shutter, int k)
    {
        const auto passes = settings.framePasses, finer = std::max (1, settings.stickPasses);
        gl::BindFramebuffer (gl::FRAMEBUFFER, overlayTarget);
        gl::Enable (gl::DEPTH_TEST);
        gl::DepthMask (0);
        gl::Enable (gl::BLEND);
        gl::BlendFunc (gl::ONE, gl::ONE);
        overlay.use();
        overlay.bind ("behind", 11, gl::TEXTURE_2D, layer);
        overlay.set ("share", 1.0f / static_cast<float> (finer));

        for (int i = 0; i < finer; ++i)
            for (const auto& stick : motion.sticksAt (seconds + ((k + i * passes + 0.5) / (passes * finer) - 0.5) * shutter))
                draw (overlay, stickMesh, stick);

        gl::Disable (gl::BLEND);
        gl::DepthMask (1);
    }

    /** 객석의 응원봉이 멀리서 한 띠로 보이는 빛. */
    static Vec3 stickGlowOf (const hvd::StageShow& show, double seconds)
    {
        Vec3 sum;
        auto count = 0;

        for (const auto& fan : show.getFans())
            if (fan.stick >= 0 && ++count > 0)
                sum = sum + show.stickColour (fan, seconds);

        return sum * (0.16 / std::max (1, count));
    }

    /** 쌓은 그림에 빛줄기와, 솟고 있는 불기둥이나 연기를 얹는다: 객석 쪽이 보이는 곳에는 그대로, 마루에는 비친 모습으로. */
    void drawGlows (const hvd::StageShow::Look& look, const hvd::StageEffects::Jets& jets, double seconds, const Vec3& stickGlow)
    {
        const auto back = normalised (camera.eye - camera.target), x = normalised (cross ({ 0, 1, 0 }, back)), y = cross (back, x);
        std::vector<float> from, directions, colours, places, standing;

        for (const auto& beam : look.beams)
        {
            append (from, beam.from);
            append (directions, beam.direction);
            append (colours, { beam.colour.x, beam.colour.y, beam.colour.z, beam.spread });
        }

        for (const auto place : hvd::StageEffects::jetPlaces)
            places.insert (places.end(), { static_cast<float> (place), static_cast<float> (place * 3.7) });

        for (const auto& performer : cast.performers)
            append (standing, performer->getPlace());

        gl::Disable (gl::DEPTH_TEST);
        gl::BindFramebuffer (gl::FRAMEBUFFER, sumTarget);
        gl::Viewport (0, 0, wide, high);
        gl::Enable (gl::BLEND);

        for (auto* program : { &beams, &mirror })
        {
            program->use();
            program->set ("eye", camera.eye);
            program->set ("forward", back * -1.0);
            program->set ("right", x * camera.tanX);
            program->set ("up", y * camera.tanY);
            program->set3 ("beamFrom", from);
            program->set3 ("beamDirection", directions);
            program->set4 ("beamColour", colours);
            program->set2 ("jetPlace", places);
            program->set ("drift", static_cast<float> (seconds * 0.35));
            program->set4 ("jet", { jets.kind == hvd::StageEffects::Blast::Kind::flame ? 0.0f : 1.0f, static_cast<float> (jets.age), static_cast<float> (jets.power),
                                    static_cast<float> (hvd::StageEffects::jetDepth) });
            program->set ("smokeLight", (look.rims[0] + look.rims[1]) * 0.0022 + look.sky * 0.06 + Vec3 { 0.25, 0.25, 0.27 });
        }

        mirror.set3 ("standing", standing);
        mirror.set ("skyGain", look.sky);
        mirror.set ("stickGlow", stickGlow);
        mirror.set ("scale", static_cast<float> (settings.framePasses));
        mirror.set ("nearFar", static_cast<float> (nearest), static_cast<float> (farthest));
        mirror.bind ("depthMap", 0, gl::TEXTURE_2D, depthImage);
        gl::BlendFunc (gl::ONE, gl::ONE);
        drawScreen();

        beams.use();
        gl::BlendFunc (gl::DST_ALPHA, gl::ONE);
        drawScreen();
        gl::Disable (gl::BLEND);
    }

    std::string finish (std::uint8_t* pixels)
    {
        const auto count = static_cast<int> (packs.size());
        const auto oldest = (nextPack - waiting + count) % count;
        const auto size = static_cast<std::size_t> (settings.width) * static_cast<std::size_t> (settings.height) * 4;
        --waiting;

        gl::BindBuffer (gl::PIXEL_PACK_BUFFER, packs[static_cast<std::size_t> (oldest)]);
        const auto* source = gl::MapBufferRange (gl::PIXEL_PACK_BUFFER, 0, static_cast<std::ptrdiff_t> (size), gl::MAP_READ_BIT);

        if (source != nullptr)
            std::memcpy (pixels, source, size);

        gl::UnmapBuffer (gl::PIXEL_PACK_BUFFER);
        gl::BindBuffer (gl::PIXEL_PACK_BUFFER, 0);
        context.pumpMessages();

        if (const auto error = gl::GetError(); source == nullptr || error != 0)
            return "그래픽 카드가 멈췄습니다 (" + std::to_string (error) + ")";

        return {};
    }

    //==============================================================================
    const hvd::DrumScene& scene;
    const StageCast& cast;
    Settings settings;
    int wide = 0, high = 0;     // 그리는 크기. 카메라가 흔들릴 몫만큼 화면보다 넓다
    Camera camera;
    std::string report;

    OffscreenGl context;
    bool opened = false, complete = true;
    std::vector<unsigned> textures, framebuffers, buffers, arrays;

    Program depth, fixedParts, restingCymbals, movingParts, overlay, relight, addEight, addOne, shrink, develop, people, peopleDepth, crowd, beams, mirror;
    Mesh fixedMesh, stickMesh;
    std::vector<Mesh> partMeshes, partShadows;
    std::vector<Mesh> performerMeshes;

    struct CrowdGroup
    {
        Mesh mesh;
        unsigned buffer = 0;
        std::vector<Instance> instances;
    };

    std::array<CrowdGroup, numFigures + 4> crowdGroups;     // 몸, 팔, 응원봉, 전구, 꽃가루
    std::vector<hvd::Confetti::Piece> pieces;
    unsigned screen = 0;

    unsigned depthImage = 0, layer = 0, layerTarget = 0, sum = 0, sumTarget = 0, overlayTarget = 0, result = 0, resultTarget = 0;
    std::array<unsigned, numBaked> baked {};
    std::array<unsigned, 2> restGlow {}, restGlowTargets {};
    ShadowMaps movingShadow, fixedShadowSets;

    struct Glow
    {
        unsigned image = 0, target = 0;
        int width = 0, height = 0, sourceWidth = 0, sourceHeight = 0;
    };

    std::array<Glow, numGlows> glows {};
    std::vector<Lights> passLights;
    std::vector<View> passViews;
    std::array<unsigned, SceneRenderer::framesBehind + 1> packs {};
    int nextPack = 0, waiting = 0;
};

//==============================================================================
StageCast::StageCast()
{
    using Role = hvd::BandMember::Role;
    auto audience = std::async (std::launch::async, [] { return std::make_unique<hvd::CrowdMeshes>(); });
    std::vector<std::future<std::unique_ptr<hvd::BandMember>>> band;

    for (const auto role : { Role::singer, Role::guitarist, Role::bassist })
        band.push_back (std::async (std::launch::async, [role] { return std::make_unique<hvd::BandMember> (role); }));

    for (auto& performer : band)
        performers.push_back (performer.get());

    crowd = audience.get();
}

SceneRenderer::SceneRenderer (const hvd::DrumScene& scene, const StageCast& cast) : impl (std::make_unique<Impl> (scene, cast)) {}
SceneRenderer::~SceneRenderer() = default;

std::string SceneRenderer::open (const Settings& settings, const std::function<bool()>& shouldStop, const std::function<void (float)>& progress)
{
    return impl->open (settings, shouldStop, progress);
}

void SceneRenderer::begin (const hvd::DrummerMotion& motion, const hvd::StageShow& show, const hvd::Confetti& confetti, double seconds)
{
    impl->begin (motion, show, confetti, seconds);
}

std::string SceneRenderer::finish (std::uint8_t* pixels)                        { return impl->finish (pixels); }
std::string SceneRenderer::describe() const                                     { return impl->report; }
