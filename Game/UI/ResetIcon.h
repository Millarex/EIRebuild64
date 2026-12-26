#pragma once
#include <cmath>

// Значок сброса прокачки в карточке героя: круговая стрелка в бронзовой рамке.
// Собран из атласа campinfo: рамка кнопки «галочка», камень из неё же, дуга из креста, наконечник из золотого шипа.
// x, y: от центра кнопки 40x40, y вниз. u, v: точки атласа 1024x1024, v вверх, как в игре.
namespace ResetIcon {
struct Point { float x, y, u, v; };
struct Mesh {
    Point points[128];
    unsigned char faces[384];
    int pointCount = 0, faceCount = 0;

    int Add(float x, float y, float u, float v)
    {
        points[pointCount] = {x, y, u, 1024 - v};
        return pointCount++;
    }
    void Face(int a, int b, int c)
    {
        faces[faceCount++] = static_cast<unsigned char>(a);
        faces[faceCount++] = static_cast<unsigned char>(b);
        faces[faceCount++] = static_cast<unsigned char>(c);
    }
    // Четыре угла: левый верхний, правый верхний, левый нижний, правый нижний.
    void Quad(int a, int b, int c, int d)
    {
        Face(a, b, c);
        Face(b, d, c);
    }
};

inline constexpr float kHalf = 20, kPixel = 40.f / 150; // сторона кнопки в атласе 150 точек
inline constexpr float kAtlasLeft = 666, kAtlasTop = 692;

// Точка кнопки «галочка» на своём месте.
inline int OnButton(Mesh& mesh, float u, float v)
{
    return mesh.Add((u - kAtlasLeft) * kPixel - kHalf, (v - kAtlasTop) * kPixel - kHalf, u, v);
}

// Рамка целиком и камень вместо галочки: чистый кусок камня, отражённый по обеим осям.
inline void Frame(Mesh& mesh)
{
    constexpr float l = 666, t = 692, r = 816, b = 842, left = 688, top = 714, right = 794, bottom = 822;
    const float strips[4][4] = {{l, t, r, top}, {l, bottom, r, b}, {l, top, left, bottom}, {right, top, r, bottom}};
    for (const auto& s : strips) {
        const int a = OnButton(mesh, s[0], s[1]), c = OnButton(mesh, s[2], s[1]);
        const int d = OnButton(mesh, s[0], s[3]), e = OnButton(mesh, s[2], s[3]);
        mesh.Quad(a, c, d, e);
    }
    constexpr float stoneLeft = 763, stoneTop = 778, stoneRight = 791, stoneBottom = 815;
    const float x0 = (left - l) * kPixel - kHalf, y0 = (top - t) * kPixel - kHalf;
    const float dx = (right - left) * kPixel / 2, dy = (bottom - top) * kPixel / 2;
    const int first = mesh.pointCount;
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x)
            mesh.Add(x0 + x * dx, y0 + y * dy, x == 1 ? stoneLeft : stoneRight, y == 1 ? stoneTop : stoneBottom);
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x) {
            const int a = first + y * 3 + x;
            mesh.Quad(a, a + 1, a + 3, a + 4);
        }
}

// Дуга с разрывом слева вверху. Поперёк дуги лежит медная перекладина креста вместе с её чёрным краем.
inline void Ring(Mesh& mesh)
{
    constexpr int steps = 28;
    constexpr float from = -.9f, to = 3.75f, middle = 8.4f, half = 2.9f;
    for (int i = 0; i <= steps; ++i) {
        const float angle = from + (to - from) * i / steps, x = std::cos(angle), y = std::sin(angle);
        // Кусок перекладины короткий, вдоль дуги он ходит туда и обратно.
        const float walk = std::fabs(std::fmod(i * .2f, 2.f) - 1);
        const float u = 747 + 15 * walk, v = 943 + 22 * walk;
        mesh.Add(x * (middle - half), y * (middle - half), u - 9.2f, v + 6.1f);
        mesh.Add(x * (middle + half), y * (middle + half), u + 9.2f, v - 6.1f);
        if (i) mesh.Quad(mesh.pointCount - 4, mesh.pointCount - 3, mesh.pointCount - 2, mesh.pointCount - 1);
    }
}

// Наконечник: золотой шип атласа, повёрнут по ходу дуги.
inline void Head(Mesh& mesh)
{
    constexpr float angle = 3.75f, turn = .3f, middle = 8.4f, scale = .235f; // turn: остриё идёт по дуге, а не по касательной
    constexpr float spike[4][2] = {{566, 9}, {537, 54}, {567, 61}, {595, 54}};
    const float cx = middle * std::cos(angle), cy = middle * std::sin(angle);
    const float ax = -std::sin(angle + turn), ay = std::cos(angle + turn); // куда смотрит остриё
    for (const auto& p : spike) {
        const float along = (54 - p[1]) * scale, side = (p[0] - 566) * scale;
        mesh.Add(cx + ax * along - ay * side, cy + ay * along + ax * side, p[0], p[1]);
    }
    mesh.Face(0, 1, 2);
    mesh.Face(0, 2, 3);
}
} // namespace ResetIcon
