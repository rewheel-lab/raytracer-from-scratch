#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <numbers>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "framework/canvas.h"

// 3D の位置や向き。x が右、y が上、z が奥
// A 3D position or direction. x points right, y points up, and z points away.
struct Vec3 {
    float x;
    float y;
    float z;
};

Vec3 operator+(Vec3 a, Vec3 b) {
    return Vec3{a.x + b.x, a.y + b.y, a.z + b.z};
}

Vec3 operator-(Vec3 a, Vec3 b) {
    return Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
}

// 3つの成分の符号を、まとめてひっくり返す。向きが反対になる
// Flip the signs of all three components. This reverses the direction.
Vec3 operator-(Vec3 v) {
    return Vec3{-v.x, -v.y, -v.z};
}

// 3つの成分を、まとめて s 倍する
// Multiply all three components by s.
Vec3 operator*(Vec3 v, float s) {
    return Vec3{v.x * s, v.y * s, v.z * s};
}

// 色どうしを掛ける。赤は赤どうし、緑は緑どうし、青は青どうしで、成分ごとに掛ける
// Multiply colors component by component: red by red, green by green, and blue by blue.
Vec3 operator*(Vec3 a, Vec3 b) {
    return Vec3{a.x * b.x, a.y * b.y, a.z * b.z};
}

// 内積。長さ1の向きどうしなら、向きのそろい具合（同じ向きで 1、直角で 0、反対向きで -1）になる
// Dot product. For unit directions, it measures how well they align: 1 for the same direction, 0 for perpendicular, and -1 for opposite directions.
float dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

// 外積。a と b の両方に直角な向きを返す。a と b を入れ替えると、向きが反対になる
// この座標系では、右 × 上 = 奥、上 × 奥 = 右、奥 × 右 = 上
// Cross product. Return a direction perpendicular to both a and b. Swapping a and b reverses the direction. In this coordinate system, right cross up is forward, up cross forward is right, and forward cross right is up.
Vec3 cross(Vec3 a, Vec3 b) {
    return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float length(Vec3 v) {
    return std::sqrt(dot(v, v));
}

Vec3 normalize(Vec3 v) {
    return v * (1.0f / length(v));  // 長さで割って、長さを1にする / Divide by the length to make the length 1.
}

// d を、法線 n（長さ1）の面で跳ね返した向き
// The direction d reflected by a surface with unit normal n.
Vec3 reflect(Vec3 d, Vec3 n) {
    // 法線の向きの成分だけを逆にする。面に沿った成分はそのまま
    // Flip only the component along the normal. Keep the component along the surface.
    return d - n * (2.0f * dot(d, n));  
}

// d を、法線 n（長さ1）の面で曲げた向き（屈折）。n は、光線が来る側を向いていること（dot(d, n) が負）
// eta は、屈折率の比。光が今いる側の屈折率 ÷ 入っていく側の屈折率（空気からガラスなら 1.0 / 1.5）
// The direction d bent by a surface with unit normal n (refraction). n must face the incoming ray (dot(d, n) is negative). eta is the ratio of refractive indices: the index on the current side divided by the index on the other side (1.0 / 1.5 from air to glass).
Vec3 refract(Vec3 d, Vec3 n, float eta) {
    // 光線と法線がなす角の cos。向かい合っていて内積は負なので、符号をひっくり返す
    // The cosine of the angle between the ray and normal. They face each other, so the dot product is negative; flip its sign.
    const float cos_i = -dot(d, n);  
    // 曲がったあとの、法線に沿った成分の長さの 2 乗。スネルの法則から出る。負になったら、曲げられない
    // The squared length of the normal component after refraction. It comes from Snell's law. A negative value means refraction is not possible.
    const float k = 1.0f - eta * eta * (1.0f - cos_i * cos_i);
    // 面に沿った成分（eta 倍に縮む）と、法線に沿った成分に分けて作る。反射と同じ考え方
    // Build it from the component along the surface (scaled by eta) and the component along the normal, using the same idea as reflection.
    return d * eta + n * (eta * cos_i - std::sqrt(k));
}

// ガラスの面で、光が反射する割合（0〜1）。シュリックの近似
// cos_i は、光線と法線がなす角の cos。真正面から見ると約 4%、ふちに近づくほど 1 に近づく
// The fraction of light reflected by a glass surface, from 0 to 1 (Schlick approximation). cos_i is the cosine of the angle between the ray and the normal. It is about 4% when viewed straight on and approaches 1 near the edge.
float schlick(float cos_i, float ior) {
    const float r = (1.0f - ior) / (1.0f + ior);
    // 真正面から見たときの割合。ガラス（1.5）なら 0.04
    // The reflectance when viewed straight on. For glass with index 1.5, it is 0.04.
    const float r0 = r * r;  
    return r0 + (1.0f - r0) * std::pow(1.0f - cos_i, 5.0f);
}

// 光線。origin から direction の向きに進む
// A ray travels from origin in the direction of direction.
struct Ray {
    Vec3 origin;
    Vec3 direction;  // 長さ1にしておく / Make the length 1.
};

// 光の量（リニア。0〜1）を、画面に出す数字（sRGB。0〜1）に直す
// 画面は、数字に比例した光り方をしない。暗いところに数字を多めに割り振る決まりがある
// Convert a linear light value from 0 to 1 to an sRGB screen value from 0 to 1. A screen does not emit light in proportion to its values, so more values are assigned to dark shades.
float linear_to_srgb(float x) {
    // 0 のすぐ近くだけは、直線でつなぐ
    // Use a straight line only very close to 0.
    if (x <= 0.0031308f) {
        return x * 12.92f;
    }
    return 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f;  // だいたい「1 / 2.2 乗」 / About "1 / 2.2 power".
}

// 0〜1 の色（Vec3 の x, y, z が赤, 緑, 青）を、画面に出す 0〜255 の Color に直す
// 計算は全部、光の量のまま進める。画面に出す直前のここで、1回だけ sRGB に直す
// Convert a color from 0 to 1 (Vec3 x, y, z are red, green, blue) to a screen Color from 0 to 255. Keep calculations in light values and convert to sRGB just once here, right before showing the image.
Color to_color(Vec3 c) {
    // 0〜1 の外の値をそのまま 255 倍して uint8_t にすると、値が化けてしまう。先に 0〜1 に切り詰める
    // Converting a value outside 0 to 1 directly to uint8_t after multiplying by 255 can wrap it. Clamp it to 0 to 1 first.
    const float r = linear_to_srgb(std::clamp(c.x, 0.0f, 1.0f));
    const float g = linear_to_srgb(std::clamp(c.y, 0.0f, 1.0f));
    const float b = linear_to_srgb(std::clamp(c.z, 0.0f, 1.0f));
    return Color{
        static_cast<uint8_t>(r * 255.0f + 0.5f),  // + 0.5 で四捨五入する / Add 0.5 to round to the nearest integer.
        static_cast<uint8_t>(g * 255.0f + 0.5f),
        static_cast<uint8_t>(b * 255.0f + 0.5f)};
}

// a と b を混ぜる。t が 0 なら a、1 なら b、その間は割合で混ぜる
// Mix a and b. When t is 0, use a; when t is 1, use b; otherwise, mix them by that amount.
Vec3 mix(Vec3 a, Vec3 b, float t) {
    return a * (1.0f - t) + b * t;
}

// 光線の向きだけで決まる、空の色。この回から、空が光のもとになる
// The sky color depends only on the ray direction. Starting in this episode, the sky is the light source.
Vec3 sky_color(Ray ray) {
    const Vec3 white = {1.0f, 1.0f, 1.0f};
    const Vec3 sky_blue = {0.5f, 0.7f, 1.0f};

    const float t = 0.5f * (ray.direction.y + 1.0f);  // 下向き 0 〜 上向き 1 / Down is 0; up is 1.
    return mix(white, sky_blue, t);  // t が大きいほど青 / A larger t is more blue.
}

// 材料の種類。光がどう跳ね返るかが変わる
// Material type. It changes how light reflects.
enum class Kind {
    // 拡散。光をいろいろな向きに跳ね返す。紙や粘土のような、ざらざらの面
    // Diffuse reflection sends light in many directions. It is like a rough surface such as paper or clay.
    diffuse,  
    // 金属。鏡と同じ向きに跳ね返す。鏡は、ざらつきが 0 の金属として扱う
    // Metal reflects in the mirror direction. Treat a mirror as metal with fuzz 0.
    metal,  
    glass,  // ガラス。光の一部を跳ね返し、残りは曲げて通す / Glass reflects some light and bends the rest as it passes through.
};

// 材料。球ごとに1つ持つ
// A material. Each sphere has one.
struct Material {
    Kind kind;
    // 0〜1 の色。光を、赤・緑・青のそれぞれ何割返すか（アルベド）。金属では、跳ね返した光に付く色になる
    // A color from 0 to 1. It sets how much red, green, and blue light is returned (albedo). For metal, it colors the reflected light.
    Vec3 color;  
    // 金属のざらつき。0 でピカピカ、大きいほどくもる。拡散では使わない
    // Metal fuzz. At 0 it is shiny; larger values make it duller. Not used for diffuse materials.
    float fuzz = 0.0f;  
    // 屈折率。空気が 1.0、水が 1.33、ガラスが 1.5 くらい、ダイヤモンドが 2.4。ガラスだけで使う
    // Index of refraction: about 1.0 for air, 1.33 for water, 1.5 for glass, and 2.4 for diamond. Used only for glass.
    float ior = 1.0f;  
};

// 球。中心と半径と材料で表す
// Sphere. Defined by its center, radius, and material.
struct Sphere {
    Vec3 center;
    float radius;
    Material material;
    bool has_frame = false;  // true なら、鏡の壁として、輪の形の枠が付く / When true, add a ring-shaped frame to the wall mirror.
    // 枠の色。枠の上では、光を跳ね返さずに、この色をそのまま返す
    // The frame color. On the frame, return this color without reflecting light.
    Vec3 frame_color = {0.0f, 0.0f, 0.0f};  
};

// 光線が球に当たったら true を返し、当たった距離を t に入れる。外れたら t は触らない
// 光線の上の点は origin + direction * t。この t が「光線を何歩進んだか」になる
// t_min 以上 t_max 以下の範囲にある解だけを、当たりとみなす
// Return true if a ray hits a sphere and store the hit distance in t. If it misses, leave t unchanged. A point on the ray is origin + direction * t; t is how far the ray travels. Only count solutions from t_min to t_max as hits.
bool hit_sphere(Ray ray, Sphere sphere, float t_min, float t_max, float& t) {
    // 光線の上の点が球の表面にある条件は、t の2次方程式 a t^2 + b t + c = 0 になる
    // A point on the ray is on the sphere when t solves the quadratic equation a t^2 + b t + c = 0.
    const Vec3 oc = ray.origin - sphere.center;
    const float a = dot(ray.direction, ray.direction);
    const float b = 2.0f * dot(oc, ray.direction);
    const float c = dot(oc, oc) - sphere.radius * sphere.radius;

    // 判別式がマイナスなら、光線のどこも球に届かない
    // If the discriminant is negative, the ray never reaches the sphere.
    const float discriminant = b * b - 4.0f * a * c;
    if (discriminant < 0.0f) {
        return false;
    }

    // 解は2つ（球に入る点と出る点）。見えるのは手前なので、まず t が小さいほうを調べる
    // There are two solutions: the entry and exit points on the sphere. The nearer one is visible, so check the smaller t first.
    const float root = std::sqrt(discriminant);
    float t_hit = (-b - root) / (2.0f * a);

    // 手前の解が範囲の外なら、奥の解を調べる。光線が球の中から出発することもあるため
    // If the nearer solution is outside the range, check the farther one. A ray can start inside a sphere.
    if (t_hit < t_min || t_hit > t_max) {
        t_hit = (-b + root) / (2.0f * a);
        if (t_hit < t_min || t_hit > t_max) {
            return false;
        }
    }

    t = t_hit;
    return true;
}

// 球は全部ここに並べる。並べた数が sphere_count
// 今までの回は、あらかじめ書いた球の、先頭から何個を使うかを sphere_count で決めていた
// この回は、場面を組み立てるとき（make_scene）に球を1つずつ足していく。足すたびに sphere_count が増える
// All spheres are listed here. sphere_count is the number placed. Earlier episodes used sphere_count to select how many prewritten spheres to use. In this episode, add spheres one at a time while building the scene with make_scene; sphere_count increases each time.
const int max_spheres = 64;
Sphere spheres[max_spheres];
int sphere_count = 0;

// 球を1つ足す。並べられる数（max_spheres）がいっぱいなら、何もしない
// Add one sphere. Do nothing if max_spheres has been reached.
void add_sphere(Vec3 center, float radius, Material material) {
    if (sphere_count >= max_spheres) {
        return;
    }
    spheres[sphere_count] = Sphere{center, radius, material};
    sphere_count++;
}

// 三角形の集まり。頂点の位置の並びと、三角形の番号の並びを、別々に持つ
// 1つの頂点を、いくつもの三角形が使い回すため。同じ頂点の位置を、何度も書かずに済む
// ラスタライザー編の第9回で作った Mesh を、そのまま使う
// A triangle mesh stores vertex positions and triangle indices in separate lists. This lets several triangles reuse one vertex instead of storing its position many times. Use Mesh from Episode 9 of the Rasterizer series as it is.
struct Mesh {
    std::vector<Vec3> positions;  // 頂点の位置 / Vertex position.
    // 3つで1つの三角形。positions の何番目の頂点を使うかの番号（0 から数える）
    // One triangle made from three vertex indices into positions (counting from 0).
    std::vector<int> indices;  
};

// OBJ ファイルを読んで、mesh に入れる。読めたら true
// OBJ は文字で書かれたファイル。ここで使うのは、頂点の行 "v x y z" と、三角形の行 "f a b c" だけ
// ほかの行（# で始まるコメントや、vn、vt など）は読み飛ばす
// ラスタライザー編の第9回で作った load_obj を、そのまま使う
// Read an OBJ file into mesh. Return true if it was read successfully. OBJ is a text file; we only use vertex lines "v x y z" and triangle lines "f a b c". Skip other lines such as comments starting with #, vn, and vt. Use load_obj from Episode 9 of the Rasterizer series as it is.
bool load_obj(const char* path, Mesh& mesh) {
    std::ifstream file(path);
    if (!file) {
        std::printf("cannot open: %s\n", path);
        std::printf("run it from Visual Studio (F5), or set the working directory to the folder that has the model file\n");
        return false;
    }

    int skipped_lines = 0;
    std::string line;
    while (std::getline(file, line)) {
        // 1行を、空白で区切って読めるようにする。最初の言葉で、何の行かが決まる
        // Read one space-separated line. The first word tells what kind of line it is.
        std::istringstream in(line);
        std::string head;
        in >> head;

        if (head == "v") {
            Vec3 p = {};
            in >> p.x >> p.y >> p.z;
            if (in.fail()) {
                skipped_lines++;
                continue;
            }
            mesh.positions.push_back(p);
        } else if (head == "f") {
            int a = 0;
            int b = 0;
            int c = 0;
            in >> a >> b >> c;

            // 番号を3つ読めなかった行と、4つ目がある行（四角形など）は、この読み方では扱えない
            // 壊れた三角形を作らないように、数だけ数えて飛ばす
            // This parser cannot handle lines with fewer than three readable indices or more than three (such as a quad). Count and skip them so they do not create broken triangles.
            std::string extra;
            if (in.fail() || (in >> extra)) {
                skipped_lines++;
                continue;
            }

            // OBJ の番号は 1 から始まる。配列の番号は 0 から
            // OBJ indices start at 1. Array indices start at 0.
            mesh.indices.push_back(a - 1);
            mesh.indices.push_back(b - 1);
            mesh.indices.push_back(c - 1);
        }
    }

    if (skipped_lines > 0) {
        std::printf("skipped lines: %d (only \"v x y z\" and \"f a b c\" are supported)\n", skipped_lines);
    }
    if (mesh.positions.empty() || mesh.indices.empty()) {
        std::printf("no triangles in: %s\n", path);
        return false;
    }

    // 大きさと位置を合わせる手がかりとして、x, y, z の最小と最大を出す。モデルによって、大きさも位置もばらばらなため
    // Print the minimum and maximum x, y, and z values as a guide for matching model size and position. Models can vary in both.
    Vec3 min_p = mesh.positions[0];
    Vec3 max_p = mesh.positions[0];
    for (const Vec3& p : mesh.positions) {
        min_p = Vec3{std::min(min_p.x, p.x), std::min(min_p.y, p.y), std::min(min_p.z, p.z)};
        max_p = Vec3{std::max(max_p.x, p.x), std::max(max_p.y, p.y), std::max(max_p.z, p.z)};
    }
    std::printf("loaded: %s\n", path);
    std::printf("vertices: %d\n", static_cast<int>(mesh.positions.size()));
    std::printf("triangles: %d\n", static_cast<int>(mesh.indices.size() / 3));
    std::printf("x: %.4f to %.4f\n", min_p.x, max_p.x);
    std::printf("y: %.4f to %.4f\n", min_p.y, max_p.y);
    std::printf("z: %.4f to %.4f\n", min_p.z, max_p.z);
    return true;
}

// 三角形。3つの頂点の位置と、材料で表す
// 頂点は a → b → c の順に並べる。この順が時計回りに見える側が、三角形の表（法線が向く側）になる
// Triangle. Defined by the positions of its three vertices and its material. Order the vertices a -> b -> c. The side that looks clockwise from the camera is the front, where the normal points.
struct Triangle {
    Vec3 a;
    Vec3 b;
    Vec3 c;
    Material material;
};

// 三角形は全部ここに並べる。球と違って数が多いので、足すたびに伸びる vector に入れる
// Store all triangles here. Unlike spheres, there are many, so use a vector that grows as triangles are added.
std::vector<Triangle> triangles;

// 光線が三角形に当たったら true を返し、当たった距離を t に、重心座標を u と v に入れる。外れたら t, u, v は触らない
// 三角形の上の点は、a から b のほうへ u、a から c のほうへ v 進んだところ：a + u * (b - a) + v * (c - a)
// 3つの頂点 a, b, c の重みは (1 - u - v, u, v)。この3つの重みが全部 0 以上なら、その点は三角形の中にある
// t_min 以上 t_max 以下の範囲にある解だけを、当たりとみなす
// If the ray hits the triangle, return true, store the hit distance in t and barycentric coordinates in u and v. If it misses, leave t, u, and v unchanged. A point on the triangle is a + u * (b - a) + v * (c - a). The vertex weights are (1 - u - v, u, v); the point is inside when all are at least 0. Only count solutions from t_min to t_max as hits.
bool hit_triangle(Ray ray, Triangle triangle, float t_min, float t_max, float& t, float& u, float& v) {
    // 光線の上の点と、三角形の上の点がぴったり重なる t, u, v を解く。球のときの2次方程式のかわりに、連立方程式を解く
    // 手早く解くための式（メラー・トゥランボアの方法）で、今は「t と u と v が出てくる箱」だと思ってよい
    // Solve for t, u, and v where a point on the ray exactly matches a point on the triangle. Solve a system of equations instead of the sphere quadratic. The Moller-Trumbore method gives a direct formula; for now, think of it as a box that returns t, u, and v.
    const Vec3 edge1 = triangle.b - triangle.a;
    const Vec3 edge2 = triangle.c - triangle.a;
    const Vec3 p = cross(ray.direction, edge2);
    const float det = dot(edge1, p);

    // det が 0 に近いのは、光線が三角形と平行なとき。平行だと当たらない。0 で割ってしまわないよう、ここで止める
    // When det is close to 0, the ray is parallel to the triangle and cannot hit it. Stop here to avoid dividing by 0.
    if (std::fabs(det) < 0.00000001f) {
        return false;
    }
    const float inv_det = 1.0f / det;

    const Vec3 s = ray.origin - triangle.a;
    const float u_hit = dot(s, p) * inv_det;
    const Vec3 q = cross(s, edge1);
    const float v_hit = dot(ray.direction, q) * inv_det;

    // 3つの重み (1 - u - v, u, v) が全部 0 以上なら、三角形の中。1つでもマイナスなら、三角形の外
    // The point is inside the triangle if all three weights (1 - u - v, u, v) are at least 0. If any is negative, it is outside.
    if (u_hit < 0.0f || v_hit < 0.0f || u_hit + v_hit > 1.0f) {
        return false;
    }

    // 光線が、どこまで進んだ点で重なるか。球のときと同じく、範囲の外なら当たりにしない
    // The point where the ray has traveled t steps. As with spheres, treat it as a miss if it is outside the allowed range.
    const float t_hit = dot(edge2, q) * inv_det;
    if (t_hit < t_min || t_hit > t_max) {
        return false;
    }

    t = t_hit;
    u = u_hit;
    v = v_hit;
    return true;
}

// mesh の三角形を、全部 triangles に足す。scale 倍に大きくして、offset の分だけ動かす。材料は全部の三角形で同じ
// Add all mesh triangles to triangles. Scale them by scale and move them by offset. Use the same material for every triangle.
void add_mesh(const Mesh& mesh, Material material, float scale, Vec3 offset) {
    const int vertex_count = static_cast<int>(mesh.positions.size());
    const int triangle_count = static_cast<int>(mesh.indices.size() / 3);
    for (int i = 0; i < triangle_count; i++) {
        const int ia = mesh.indices[i * 3];
        const int ib = mesh.indices[i * 3 + 1];
        const int ic = mesh.indices[i * 3 + 2];

        // ファイルは外から来るものなので、壊れているかもしれない。番号が頂点の外を指していたら、その三角形は飛ばす
        // 配列の外を読むと、プログラムが壊れるため
        // Files come from outside and may be damaged. If an index points outside the vertex list, skip that triangle. Reading outside an array would break the program.
        if (ia < 0 || ia >= vertex_count || ib < 0 || ib >= vertex_count || ic < 0 || ic >= vertex_count) {
            continue;
        }

        triangles.push_back(Triangle{
            mesh.positions[ia] * scale + offset,
            mesh.positions[ib] * scale + offset,
            mesh.positions[ic] * scale + offset,
            material});
    }
}

// 光線が最初に当たったものの情報
// Information about the first thing a ray hits.
struct Hit {
    float t;  // 光線の始点から、当たった点までの距離 / Distance from the ray origin to the hit point.
    // 当たった球の番号。spheres の何番目か。三角形に当たったときは -1
    // The index of the hit sphere in spheres. It is -1 for a triangle hit.
    int index;  
    Vec3 point;  // 当たった点 / The hit point.
    Vec3 normal;  // 当たった点の法線（長さ1） / The unit normal at the hit point.
    // 当たったものの材料。球でも三角形でも、ここから取り出す
    // The material of the hit object. Get it here for either a sphere or a triangle.
    Material material;  
    float u;  // 三角形に当たったときの重心座標。球では使わない / Barycentric coordinates at a triangle hit. Not used for spheres.
    float v;
};

// 全部の球と三角形を調べて、一番手前に当たったものを hit に入れる。何にも当たらなければ false
// t_min より近い当たりは無視する
// Check all spheres and triangles and store the closest hit in hit. Return false if nothing is hit. Ignore hits closer than t_min.
bool hit_scene(Ray ray, float t_min, Hit& hit) {
    // これまでで一番近い当たりの距離。最初は「とても遠く」にしておく
    // The closest hit so far. Start with a very large distance.
    float closest = 1e30f;  
    int closest_index = -1;  // 一番近い球の番号 / The closest sphere index.
    int closest_triangle = -1;  // 一番近い三角形の番号 / The closest triangle index.
    float closest_u = 0.0f;
    float closest_v = 0.0f;

    for (int i = 0; i < sphere_count; i++) {
        float t = 0.0f;
        // closest より遠いものは範囲の外になる。だから、当たったら必ずこれまでより近い
        // Anything farther than closest is outside the range. So any hit is closer than the previous one.
        if (hit_sphere(ray, spheres[i], t_min, closest, t)) {
            closest = t;
            closest_index = i;
        }
    }

    // 三角形も、球と同じように調べる。球に当たっていても、それより近ければ、三角形のほうが選ばれる
    // Test triangles like spheres. If a triangle hit is closer than a sphere hit, choose the triangle.
    const int triangle_count = static_cast<int>(triangles.size());
    for (int i = 0; i < triangle_count; i++) {
        float t = 0.0f;
        float u = 0.0f;
        float v = 0.0f;
        if (hit_triangle(ray, triangles[i], t_min, closest, t, u, v)) {
            closest = t;
            closest_triangle = i;
            closest_u = u;
            closest_v = v;
        }
    }

    if (closest_triangle >= 0) {
        // 三角形のほうが近い。法線は、2つの辺の外積の向き。長さを1にそろえる
        // 頂点が表から見て時計回りなら、法線は表（外側）を向く
        // The triangle is closer. Its normal points along the cross product of two edges; normalize it. If vertices are clockwise from the front, the normal points out of the front side.
        const Triangle& triangle = triangles[closest_triangle];
        hit.t = closest;
        hit.index = -1;
        hit.point = ray.origin + ray.direction * closest;
        hit.normal = normalize(cross(triangle.b - triangle.a, triangle.c - triangle.a));
        hit.material = triangle.material;
        hit.u = closest_u;
        hit.v = closest_v;
        return true;
    }

    if (closest_index < 0) {
        return false;
    }

    hit.t = closest;
    hit.index = closest_index;
    hit.point = ray.origin + ray.direction * closest;
    // 法線は、中心から当たった点へ向かう向き。半径で割って長さを1にする
    // The normal points from the center to the hit point. Divide by the radius to make it unit length.
    hit.normal = (hit.point - spheres[closest_index].center) * (1.0f / spheres[closest_index].radius);
    hit.material = spheres[closest_index].material;
    return true;
}

// 乱数の「今の状態」。呼ぶたびに、次の数へ進める。0 にしてはいけない（0 からは、いつまでも 0 しか出ない）
// The current state of the random number generator. It advances on each call. Do not set it to 0, or it will only produce 0 forever.
uint32_t random_state = 1;

// 0 以上 1 未満のランダムな数を返す。決まった計算で、バラバラに見える数を作っている（中身は番外編「乱数の話」で）
// Return a random number from 0 up to, but not including, 1. A fixed calculation makes numbers that look random (see the extra episode "Random Numbers").
float random_float() {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    // 上の24ビットだけを使う。float が過不足なく表せる桁数なので、1.0 にはならない
    // Use only the upper 24 bits. float has enough precision for this, so the value does not become 1.0.
    return static_cast<float>(random_state >> 8) * (1.0f / 16777216.0f);
}

// ランダムな向き（長さ1）を返す。どの向きも、同じ確率で出る
// Return a random unit direction. Every direction has the same chance.
Vec3 random_direction() {
    while (true) {
        // -1 〜 1 の立方体の中に、ランダムな点を取る
        // Pick a random point inside the cube from -1 to 1.
        const Vec3 p = {random_float() * 2.0f - 1.0f, random_float() * 2.0f - 1.0f, random_float() * 2.0f - 1.0f};
        const float length_squared = dot(p, p);

        // 球の中に入った点だけを使う。立方体のままだと、角の向きが出やすくなって、向きが偏る
        // 中心に近すぎる点も捨てる。長さが 0 に近いと、長さ1にそろえられない
        // Use only points inside the sphere. Sampling the whole cube favors corner directions and makes the distribution uneven. Also reject points too close to the center, since a near-zero length cannot be normalized.
        if (length_squared <= 1.0f && length_squared > 0.0001f) {
            return normalize(p);  // 長さを1にして、向きだけにする / Normalize it to length 1 so only its direction remains.
        }
    }
}

// ランダムな点を、半径1の円の中から選んで返す（z は 0）。どの場所も、同じ確率で出る
// Return a random point inside a unit disk (z is 0). Every point has the same chance.
Vec3 random_in_unit_disk() {
    while (true) {
        // -1 〜 1 の正方形の中に、ランダムな点を取る
        // Pick a random point inside the square from -1 to 1.
        const Vec3 p = {random_float() * 2.0f - 1.0f, random_float() * 2.0f - 1.0f, 0.0f};

        // 円の中に入った点だけを使う。正方形のままだと、角の近くが出やすくなって、点が偏る
        // Use only points inside the circle. A square would select points near its corners more often and make the distribution uneven.
        if (dot(p, p) <= 1.0f) {
            return p;
        }
    }
}

// center に半径 radius の球を置いても、すでにある球と重ならなければ true
// ぴったりくっつく位置は避けて、すき間（gap）を少し空ける
// Return true if a sphere with radius radius can be placed at center without overlapping existing spheres. Avoid positions that touch exactly; leave a small gap.
bool is_free_place(Vec3 center, float radius) {
    const float gap = 0.05f;
    for (int i = 0; i < sphere_count; i++) {
        // 空洞のガラス玉の内側の球は、半径がマイナス。距離と比べるので、絶対値にする
        // The inner sphere of a hollow glass ball has a negative radius. Use its absolute value when comparing distances.
        const float other_radius = std::fabs(spheres[i].radius);
        if (length(center - spheres[i].center) < radius + other_radius + gap) {
            return false;
        }
    }
    return true;
}

// 小さな枝豆の球を、地面の上のランダムな位置に count 個散らす
// 材料もランダムに選ぶ。大半はふつうの枝豆（緑の拡散）で、ときどき金属やガラスが混じる
// Scatter count small edamame spheres at random positions on the ground. Choose materials at random: most are regular green diffuse edamame, with occasional metal or glass.
void scatter_edamame(int count) {
    int placed = 0;
    int tries = 0;
    // 置ける場所が見つからなくても、いつか終わるように、試す回数に上限を付ける
    // Limit the number of placement attempts so the loop eventually ends even if no open spot is found.
    while (placed < count && tries < 1000) {
        tries++;

        // 半径は 0.12〜0.25。地面に乗せるので、中心の高さは半径と同じ
        // Radius from 0.12 to 0.25. To rest on the ground, the center height equals the radius.
        const float radius = 0.12f + random_float() * 0.13f;
        const Vec3 center = {random_float() * 9.0f - 4.5f, radius, 1.5f + random_float() * 7.0f};

        // 重なる場所は使えない。選び直す
        // Overlapping positions are not allowed. Choose another one.
        if (!is_free_place(center, radius)) {
            continue;
        }

        Material material = {};
        const float pick = random_float();
        if (pick < 0.7f) {
            // 枝豆。緑の濃さを少しずつ変える
            // Edamame. Vary the shades of green a little.
            const float g = 0.5f + random_float() * 0.25f;
            material = Material{Kind::diffuse, Vec3{g * 0.55f, g, g * 0.3f}};
        } else if (pick < 0.85f) {
            // 金属。金色か銀色。ざらつきはランダム
            // Metal, in gold or silver. Roughness is chosen at random.
            Vec3 color = {0.95f, 0.93f, 0.88f};
            if (random_float() < 0.5f) {
                color = Vec3{1.0f, 0.65f, 0.2f};
            }
            material = Material{Kind::metal, color, random_float() * 0.2f};
        } else {
            material = Material{Kind::glass, Vec3{1.0f, 1.0f, 1.0f}, 0.0f, 1.5f};
        }
        add_sphere(center, radius, material);
        placed++;
    }
}

// ずんだもんがデザインした場面を組み立てる。main の最初に1回だけ呼ぶ
// 地面は y = 0。球は、中心の高さを半径と同じにすると、地面に乗る
// Build the scene designed by Zundamon. Call this once at the start of main. The ground is at y = 0. A sphere rests on it when its center height equals its radius.
void make_scene() {
    // 主役のずんだ餅。緑の拡散の球
    // The main zunda mochi. A green diffuse sphere.
    add_sphere(Vec3{0.0f, 1.0f, 5.0f}, 1.0f, Material{Kind::diffuse, Vec3{0.45f, 0.75f, 0.25f}});

    // 左にガラス玉。右に金の球。ほかの球と重ならないように置く（重なると、光の通り方が現実とずれて、ゆがんだ絵になる）
    // Place a glass ball on the left and a gold sphere on the right. Keep them from overlapping other spheres; overlap changes how light travels and distorts the image.
    add_sphere(Vec3{-2.1f, 0.9f, 4.5f}, 0.9f, Material{Kind::glass, Vec3{1.0f, 1.0f, 1.0f}, 0.0f, 1.5f});
    add_sphere(Vec3{2.2f, 0.8f, 4.7f}, 0.8f, Material{Kind::metal, Vec3{1.0f, 0.65f, 0.2f}, 0.05f});

    // 手前に、シャボン玉のような空洞のガラス玉。外側の球と、半径がマイナスの内側の球を重ねる
    // A hollow glass ball like a soap bubble in front. Overlap an outer sphere with an inner sphere that has a negative radius.
    add_sphere(Vec3{1.2f, 0.4f, 3.0f}, 0.4f, Material{Kind::glass, Vec3{1.0f, 1.0f, 1.0f}, 0.0f, 1.5f});
    add_sphere(Vec3{1.2f, 0.4f, 3.0f}, -0.32f, Material{Kind::glass, Vec3{1.0f, 1.0f, 1.0f}, 0.0f, 1.5f});

    // 小さな枝豆を散らす
    // Scatter small edamame.
    scatter_edamame(36);

    // 地面は最後に足す。半径 1000 の巨大な球なので、先に足すと、散らすときの距離の確認で、地面の近くが全部「重なっている」ことになる
    // 上の端が y = 0 になる位置に置く。色は、木のテーブルのような茶色
    // Add the ground last. It is a huge sphere with radius 1000; if added first, its distance makes every spot near the ground look occupied while scattering other spheres. Place it so its top is at y = 0. Use a wood-table brown color.
    add_sphere(Vec3{0.0f, -1000.0f, 0.0f}, 1000.0f, Material{Kind::diffuse, Vec3{0.8f, 0.55f, 0.35f}});

    // 銀色のティーポット。ラスタライザー編の第9回と同じ teapot.obj を読んで、三角形として場面に足す
    // teapot.obj は、y が 0〜2.43、x が -2.19〜2.68、z が -1.24〜1.24（load_obj が出す最小と最大）。底が y = 0 なので、地面にそのまま乗る
    // 0.39 倍にして、手前の真ん中あたりに置く。左の大きなガラス玉と右の空洞のガラス玉のあいだで、ほかの球とも重ならない場所を選んである
    // カメラからの距離は約 4.8。ピントの面（6.5）に近いので、ボケが小さく、くっきり見える
    // ほかのモデル（cube.obj、donut.obj）を読むときは、ここの名前と、大きさと位置を、そのモデルの最小と最大に合わせて直す
    // Silver teapot. Read teapot.obj from Episode 9 of the Rasterizer series and add it to the scene as triangles. Its bounds are y 0 to 2.43, x -2.19 to 2.68, z -1.24 to 1.24 (from load_obj). Since its bottom is at y = 0, it rests on the ground. Scale it by 0.39 and place it near the front center, between the large glass ball on the left and hollow glass ball on the right, without overlap. It is about 4.8 units from the camera, near the focus plane (6.5), so it stays sharp. For other models such as cube.obj and donut.obj, adjust the name, scale, and position to fit their bounds.
    Mesh mesh;
    if (load_obj("teapot.obj", mesh)) {
        const Material silver = Material{Kind::metal, Vec3{0.95f, 0.93f, 0.88f}, 0.02f};
        add_mesh(mesh, silver, 0.39f, Vec3{-0.19f, 0.0f, 3.26f});
    }
}

// 確かめ用の場面。三角形を1枚だけ置く（show_barycentric が true のときに使う）
// 画面の真ん中あたりに、頂点 a が左下、b が上、c が右下になるように置く。a → b → c は、カメラから見て時計回り
// Test scene with one triangle, used when show_barycentric is true. Place it near screen center with a at lower left, b at the top, and c at lower right. From the camera, a -> b -> c is clockwise.
void make_one_triangle() {
    const Material white = Material{Kind::diffuse, Vec3{1.0f, 1.0f, 1.0f}};
    triangles.push_back(Triangle{Vec3{-2.0f, -0.6f, 5.0f}, Vec3{-0.8f, 2.2f, 5.0f}, Vec3{1.2f, -0.2f, 5.0f}, white});
}

// 壁の鏡に付ける、輪の形の枠。軸（カメラの正面を通る線）からの距離がこの範囲の場所は、鏡にならず枠になる
// 枠があると、鏡に映った鏡が何段目まで続いているかが、色で見える
// The ring-shaped frame on a mirror wall. Locations whose distance from the axis (the line through the camera and straight ahead) falls in this range become frame instead of mirror. The frame color shows how many mirror reflections deep the image goes.
const float frame_inner = 5.0f;
const float frame_outer = 8.0f;

// 跳ね返る回数の上限。鏡に映った鏡に映った……や、ざらざらの面で跳ね返り続ける光線が、いつまでも終わらないようにする
// The maximum number of bounces, so rays cannot continue forever between mirrors or bounce forever on rough surfaces.
const int max_depth = 20;

// 光線が当たった面で、どの向きに跳ね返るかを決める。跳ね返る光線を bounced に入れて true を返す
// 光が面の下にもぐって、吸収されたことにするときは、false を返す。その場合、bounced は触らない
// Choose the bounce direction for a ray that hits a surface. Store the bounced ray in bounced and return true. If the ray goes below the surface and is absorbed, return false without changing bounced.
bool bounce(Ray ray, Hit hit, Ray& bounced) {
    const Material material = hit.material;
    Vec3 direction = {0.0f, 0.0f, 0.0f};

    if (material.kind == Kind::metal) {
        // 金属は、鏡と同じ向きに跳ね返る。ざらつき（fuzz）の分だけ、向きをランダムにずらす
        // ずらす大きさは、ランダムな向き（長さ1）の fuzz 倍。fuzz が 0 なら、ずれずに鏡のままになる
        // Metal reflects in the mirror direction, then randomly offsets it by fuzz. The offset has the size of a random unit direction times fuzz. If fuzz is 0, there is no offset and it stays a mirror.
        direction = reflect(ray.direction, hit.normal) + random_direction() * material.fuzz;

        // ずらしたせいで、面の下にもぐってしまうことがある。そのときは、光が吸収されたことにして、光を返さない
        // 入ってくる向きと出ていく向きは、面をはさんで反対側のはず。法線との内積の符号が同じなら、面の下にもぐっている
        // 外から当たる球も、中から当たる壁も、これで調べられる
        // The offset can move the ray below the surface. Treat the light as absorbed and return no light. The incoming and outgoing directions should be on opposite sides of the surface; matching signs for their dot products with the normal mean the ray went below it. This works for spheres hit from outside and walls hit from inside.
        if (dot(ray.direction, hit.normal) * dot(direction, hit.normal) >= 0.0f) {
            return false;
        }
    } else if (material.kind == Kind::glass) {
        // ガラスは、光の一部を反射して、残りを屈折させて通す。どちらにするかは、確率で選ぶ
        // 表から当たったか、裏から当たったか。光線が法線と向かい合っていれば（内積がマイナス）、表から
        // Glass reflects some light and refracts the rest. Choose which happens by chance. If the ray faces the normal (negative dot product), it hit the front side; otherwise, it hit the back.
        const bool front = dot(ray.direction, hit.normal) < 0.0f;

        // 光線が来る側を向いた法線と、屈折率の比を決める
        // Choose the normal facing the incoming ray and the ratio of refractive indices.
        Vec3 n = hit.normal;
        float eta = 1.0f / material.ior;  // 空気 → ガラス / Air -> glass
        if (!front) {
            n = -n;  // 中から当たったら、法線を光線の側に向ける / If the ray hits from inside, point the normal toward the ray.
            eta = material.ior;  // ガラス → 空気 / Glass -> air
        }

        // ガラスから空気へ出るとき、角度が浅いと、光は外へ出られずに全部はね返る（全反射）
        // そのとき refract の k がマイナスになる。マイナスの平方根は NaN になるので、屈折させてはいけない
        // When light leaves glass for air at a shallow angle, it cannot escape and all of it reflects (total internal reflection). Then k in refract is negative. Its square root would be NaN, so do not refract the ray.
        const float cos_i = -dot(ray.direction, n);
        const bool cannot_refract = eta * eta * (1.0f - cos_i * cos_i) > 1.0f;
        if (cannot_refract || random_float() < schlick(cos_i, material.ior)) {
            direction = reflect(ray.direction, n);
        } else {
            direction = refract(ray.direction, n, eta);
        }
    } else {
        // ざらざらの面（拡散反射）は、光をいろいろな向きに跳ね返す。どこへ跳ねるか分からないので、向きはランダムに1つ選ぶ
        // Rough surfaces (diffuse reflection) send light in many directions. Since we do not know which way it goes, choose a random direction.
        direction = random_direction();

        // 面の内側を向いたら、ひっくり返す。内側に向かった光線は、面の中にもぐってしまう
        // If it points into the surface, flip it. A ray pointing inward would go below the surface.
        if (dot(direction, hit.normal) < 0.0f) {
            direction = -direction;
        }
    }

    // ずらしたあとは長さが 1 ではなくなるので、そろえる。光線の向きは、いつも長さ1にしておく
    // The offset changes the length from 1, so normalize it. Ray directions must always have length 1.
    bounced = Ray{hit.point, normalize(direction)};
    return true;
}

// 確かめ用の表示。true にすると、見え方を確かめる色になる
//   show_sides … ガラスに2回目に当たった面が、表（外側）なら青、裏（内側）なら赤になる
//   show_nan … 向きが NaN になった光線が、マゼンタになる
//   show_barycentric … 場面を三角形1枚だけにして、当たった位置の重心座標を色にする
//       赤が 1 - u - v（a の重み）、緑が u（b の重み）、青が v（c の重み）。マイナスの重みは、0（暗い）と同じに見える
// Test view: when true, use colors that help check the result. show_sides is blue for the front and red for the back on the second glass hit. show_nan makes rays with a NaN direction magenta. show_barycentric uses a scene with one triangle and colors the hit by barycentric coordinates: red is 1 - u - v (weight for a), green is u (weight for b), and blue is v (weight for c). Negative weights look like 0 (dark).
const bool show_sides = false;
const bool show_nan = false;
const bool show_barycentric = false;

// 3つの成分のどれかが NaN なら true。NaN は「数ではない値」で、マイナスの平方根を取ったときなどに出てくる
// Return true if any of the three components is NaN. NaN means "not a number" and can result from taking the square root of a negative number.
bool has_nan(Vec3 v) {
    return std::isnan(v.x) || std::isnan(v.y) || std::isnan(v.z);
}

// 光線が運んでくる色を求める。depth は、ここまでに何回跳ね返ったか
// Find the color carried by a ray. depth is the number of bounces so far.
Vec3 trace(Ray ray, int depth) {
    // 自分を呼ぶ関数は、まず「どこで止まるか」を書く。上限まで跳ね返ったら、そこで打ち切る
    // For a recursive function, first define where it stops. Stop after reaching the bounce limit.
    if (depth >= max_depth) {
        return Vec3{0.0f, 0.0f, 0.0f};
    }

    // 当たらなければ空の色
    // If there is no hit, use the sky color.
    Hit hit = {};
    if (!hit_scene(ray, 0.001f, hit)) {
        if (show_barycentric) {
            // 確かめ用。空の色だと、三角形の色と見分けにくいので、暗いグレーにする
            // Test view: use dark gray for the sky so it is easy to tell apart from triangle colors.
            return Vec3{0.1f, 0.1f, 0.1f};  
        }
        return sky_color(ray);  // 空へ抜けた光線は、空の光を持ち帰る / A ray that escapes into the sky carries back the sky light.
    }

    // 確かめ用。三角形に当たったら、当たった位置の重心座標 (1 - u - v, u, v) を、赤・緑・青の色にして返す
    // 球に当たったときは hit.index が 0 以上、三角形に当たったときは -1
    // Test view: if a triangle is hit, return its barycentric coordinates (1 - u - v, u, v) as red, green, and blue. hit.index is 0 or more for a sphere and -1 for a triangle.
    if (show_barycentric && hit.index < 0) {
        return Vec3{
            std::clamp(1.0f - hit.u - hit.v, 0.0f, 1.0f),
            std::clamp(hit.u, 0.0f, 1.0f),
            std::clamp(hit.v, 0.0f, 1.0f)};
    }

    // 確かめ用。2回目に当たったのがガラスなら、表から当たったか、裏から当たったかを色にして返す
    // Test view: if the second hit is glass, return blue for the front side and red for the back side.
    if (show_sides && depth == 1 && hit.material.kind == Kind::glass) {
        if (dot(ray.direction, hit.normal) < 0.0f) {
            return Vec3{0.0f, 0.3f, 1.0f};  // 表からは青 / Blue when hit from the front.
        }
        return Vec3{1.0f, 0.0f, 0.0f};  // 裏からは赤 / Red when hit from the back.
    }

    // 鏡の壁でも、枠の上は跳ね返さない。枠の色を、そのまま返す
    // 枠は球にだけ付く。球以外（index が -1）に当たったときは、spheres の外を読まないように、調べない
    // Even on a mirror wall, do not reflect on the frame. Return the frame color as is. Frames apply only to spheres. Do not check them for other hits (index -1), or the code could read past spheres.
    if (hit.index >= 0 && spheres[hit.index].has_frame) {
        const float from_axis = length(Vec3{hit.point.x, hit.point.y, 0.0f});
        if (from_axis >= frame_inner && from_axis <= frame_outer) {
            return spheres[hit.index].frame_color;
        }
    }

    // どの向きに跳ね返るかは、材料で決まる。吸収されたら、光は届かない
    // 出発点から 0.001 より近い当たりは無視しているおかげで、跳ね返った光線は自分の表面に当たらない
    // The material decides which way the ray bounces. If it is absorbed, no light reaches us. Ignoring hits closer than 0.001 to the ray origin keeps a bounced ray from hitting its own surface.
    Ray bounced = {};
    if (!bounce(ray, hit, bounced)) {
        return Vec3{0.0f, 0.0f, 0.0f};
    }

    // 確かめ用。向きが NaN になった光線は、目立つ色（マゼンタ）にして返す
    // Test view: give rays with a NaN direction a bright magenta color.
    if (show_nan && has_nan(bounced.direction)) {
        return Vec3{1.0f, 0.0f, 1.0f};
    }

    // 跳ね返った先の光を、もう一度 trace で調べる（関数が自分自身を呼ぶ。再帰）
    // 持ち帰った光に、材料の色を掛ける。赤い面なら赤い光を多めに、金なら黄色っぽい光を返す
    // Trace the bounced ray again (the function calls itself recursively). Multiply the returned light by the material color: a red surface returns more red light, and gold returns yellowish light.
    return hit.material.color * trace(bounced, depth + 1);
}

// 度をラジアンに直す。sin・cos・tan は、角度をラジアンで受け取る
// Convert degrees to radians. sin, cos, and tan take angles in radians.
float to_radians(float degrees) {
    return degrees * std::numbers::pi_v<float> / 180.0f;
}

// カメラ。位置と、向きと、レンズで決まる
// 向きは、左右の向き（ヨー）と上下の向き（ピッチ）の2つの角度（ラジアン）で持つ
// The camera is defined by its position, direction, and lens. Store the direction as two angles in radians: yaw (left and right) and pitch (up and down).
struct Camera {
    Vec3 position;
    float yaw;  // 0 で +Z（奥）を向き、増やすと右へ回る / At 0, face +Z (forward). Increasing the value turns right.
    float pitch;  // 0 で水平を向き、増やすと下を向く / At 0, look straight ahead. Increasing the value looks down.
    // 視野角（ラジアン）。大きいほど広く映り（広角）、小さいほど狭い範囲が大きく映る（望遠）
    // Field of view in radians. Larger values show a wider view; smaller values show a narrower, zoomed-in view.
    float fov;  
    // ピントが合う距離。この距離の面の上にあるものは、くっきり映る
    // The focus distance. Objects on the plane at this distance appear sharp.
    float focus_distance;  
    // レンズの半径。0 なら、どの距離にもピントが合う。大きいほど、ピントの外がぼける
    // The lens radius. At 0, every distance is in focus. A larger value blurs objects outside the focus plane.
    float lens_radius;  
};

// カメラの向きを表す、長さ1の3本の矢印。カメラから見た、前・右・上
// Three unit arrows for the camera direction: forward, right, and up as seen from the camera.
struct Axes {
    Vec3 forward;
    Vec3 right;
    Vec3 up;
};

// カメラの向きから、前・右・上の矢印を作る
// Make the forward, right, and up arrows from the camera direction.
Axes make_axes(const Camera& camera) {
    // 前は、2つの角度から作る。ピッチが大きいほど、水平の成分（cos）が縮んで、下向きの成分（sin）が増える
    // y にマイナスが付くのは、ピッチを増やすと下を向くため
    // Forward is made from two angles. As pitch grows, the horizontal component (cos) shrinks and the downward component (sin) grows. The y sign is negative because increasing pitch looks down.
    const Vec3 forward = {
        std::cos(camera.pitch) * std::sin(camera.yaw),
        -std::sin(camera.pitch),
        std::cos(camera.pitch) * std::cos(camera.yaw)};

    // 右は、真上と前の両方に直角な向き。この座標系では「真上 × 前」が右になる
    // 真上や真下を向くと、真上と前が平行になって、外積がほぼ 0 になる。右の向きが決まらず、真上を越えると右が反対に入れ替わる
    // だから、ピッチは 89 度までにする（main で止める）
    // Right is perpendicular to both up and forward. In this coordinate system, up cross forward is right. Looking straight up or down makes up and forward parallel, so their cross product is nearly 0; right is undefined and flips past vertical. Limit pitch to 89 degrees (in main).
    const Vec3 right = normalize(cross(Vec3{0.0f, 1.0f, 0.0f}, forward));

    // 上は、前と右の両方に直角な向き。右は水平のままなので、前を上下に傾けると、上も一緒に傾く
    // Up is perpendicular to both forward and right. Right stays horizontal, so tilting forward up or down also tilts up.
    const Vec3 up = cross(forward, right);

    return Axes{forward, right, up};
}

// 画面の (u, v) を通る光線を作る。u は左端が -1・右端が 1、v は下端が -1・上端が 1
// aspect は、画面の縦横比（横 ÷ 縦）
// Make a ray through screen position (u, v). u runs from -1 at the left to 1 at the right; v runs from -1 at the bottom to 1 at the top. aspect is the screen aspect ratio (width / height).
Ray make_ray(const Camera& camera, const Axes& axes, float aspect, float u, float v) {
    // スクリーンは、カメラの前、距離 1 の位置に置く。幅の半分は tan(視野角 ÷ 2)
    // 視野角が 90 度なら tan(45 度) = 1 で、今までの回と同じ「幅が -1 〜 1」になる
    // Place the screen 1 unit in front of the camera. Half the screen width is tan(field of view / 2). With a 90-degree field of view, tan(45 degrees) = 1, so the width is -1 to 1 as in earlier episodes.
    const float half_width = std::tan(camera.fov * 0.5f);

    // 高さは幅より短いので、縦横比で割る。割らないと横に引き伸ばされる
    // The screen is shorter than it is wide, so divide by the aspect ratio. Otherwise it stretches horizontally.
    const float half_height = half_width / aspect;

    // ピクセルに向かう向き。前に 1 進んで、右と上に、u と v の分だけずれる（長さは 1 ではない）
    // The direction toward a pixel: move forward by 1, then shift right and up by u and v (its length is not 1).
    const Vec3 through_pixel = axes.forward + axes.right * (u * half_width) + axes.up * (v * half_height);

    // ピントが合う面の上の、ねらう点。ピクセルに向かう向きを、ピントの距離の分だけ伸ばした先
    // 前に進んだ距離が focus_distance になる点が集まった面が、ピントの面になる
    // The target point on the focus plane: extend the direction toward the pixel by the focus distance. The focus plane is where points reached after moving forward by focus_distance gather.
    const Vec3 target = camera.position + through_pixel * camera.focus_distance;

    // 光線の始点は、カメラの位置ではなく、レンズの円の中のランダムな点にする。レンズの半径が 0 なら、いつもカメラの位置になる
    // Choose the ray origin as a random point inside the lens disk instead of the camera position. If the lens radius is 0, use the camera position.
    const Vec3 lens = random_in_unit_disk() * camera.lens_radius;
    const Vec3 origin = camera.position + axes.right * lens.x + axes.up * lens.y;

    // レンズのどこを通っても、ピントの面の上の同じ点をねらう。だから、その面の上のものは、1点に集まってくっきり映る
    // 面より手前や奥のものは、通る場所によって違う点に当たるので、ばらけてぼける
    // Every point on the lens aims at the same point on the focus plane, so objects on that plane appear sharp. Objects in front of or behind it hit different points as the ray passes through the lens, so they appear blurred.
    return Ray{origin, normalize(target - origin)};
}

// 2つのカメラが、全部の値まで同じなら true。1つでも違えば false
// 位置・向き・視野角・ピント・レンズのどれが変わっても、絵は変わる
// Return true if all values in the two cameras are the same. Return false if any value differs. The image changes if the position, direction, field of view, focus, or lens changes.
bool same_camera(const Camera& a, const Camera& b) {
    return a.position.x == b.position.x && a.position.y == b.position.y && a.position.z == b.position.z &&
        a.yaw == b.yaw && a.pitch == b.pitch && a.fov == b.fov &&
        a.focus_distance == b.focus_distance && a.lens_radius == b.lens_radius;
}

// (x, y) のピクセルを color にする
// Set the pixel at (x, y) to color.
void set_pixel(Canvas& canvas, int x, int y, Color color) {
    // 画面の外は何もしない。はみ出して pixels の外を書くと、プログラムが壊れるため
    // Do nothing outside the screen. Writing past pixels would break the program.
    if (x < 0 || x >= canvas.width || y < 0 || y >= canvas.height) {
        return;
    }
    canvas.pixels[y * canvas.width + x] = color;
}

// 確かめ用の帯。画面の左上に、同じ大きさの帯を2本、横に並べる
//   左：白と黒を1ピクセルずつ交互に並べた縞。光の量は、ちょうど白の半分になる
//   右：光の量 0.5 のグレー
// 帯の外は、color をそのまま返す
// Test bands: place two equal-sized horizontal bands side by side in the top-left corner. Left: alternating white and black pixels, with half the light value of white. Right: gray with light value 0.5. Outside the bands, return color unchanged.
Vec3 gray_bands(int x, int y, Vec3 color) {
    const int left = 8;
    const int top = 8;
    const int band_width = 48;
    const int band_height = 24;

    if (y < top || y >= top + band_height) {
        return color;
    }

    if (x >= left && x < left + band_width) {
        if (x % 2 == 0) {
            return Vec3{1.0f, 1.0f, 1.0f};
        }
        return Vec3{0.0f, 0.0f, 0.0f};
    }

    if (x >= left + band_width && x < left + band_width * 2) {
        return Vec3{0.5f, 0.5f, 0.5f};
    }

    return color;
}

// バイト列の offset 番目に、2バイトの整数を書く
// BMP の数は、小さい桁のバイトから先に並べる（リトルエンディアン）。読むときの read_int16 の逆
// Write a 2-byte integer at offset in the byte array. BMP numbers are stored from the least significant byte first (little-endian), the reverse of read_int16.
void write_int16(std::vector<uint8_t>& bytes, size_t offset, int value) {
    bytes[offset] = static_cast<uint8_t>(value & 0xff);
    bytes[offset + 1] = static_cast<uint8_t>((value >> 8) & 0xff);
}

// バイト列の offset 番目に、4バイトの整数を書く
// Write a 4-byte integer at offset in the byte array.
void write_int32(std::vector<uint8_t>& bytes, size_t offset, int value) {
    bytes[offset] = static_cast<uint8_t>(value & 0xff);
    bytes[offset + 1] = static_cast<uint8_t>((value >> 8) & 0xff);
    bytes[offset + 2] = static_cast<uint8_t>((value >> 16) & 0xff);
    bytes[offset + 3] = static_cast<uint8_t>((value >> 24) & 0xff);
}

// canvas の絵を、BMP ファイルに保存する。保存できたら true
// 24 ビット（1ピクセルが3バイト）で、圧縮しない形で書く。ペイントや写真のアプリで開ける
// 読むときと同じ、並び方の決まりが3つある
//   1. 色は、青・緑・赤の順に並べる（Color は赤・緑・青）
//   2. 1行の長さは、4バイトの倍数にそろえる。足りない分は、行の終わりに詰め物（0）を入れる
//   3. 行は、画像の一番下の行から順に並べる
// Save the canvas image to a BMP file. Return true if it was saved. Write an uncompressed 24-bit image (3 bytes per pixel), which can be opened in Paint or a photo app. Use the same three layout rules as when reading: 1. Store colors in blue, green, red order (Color uses red, green, blue). 2. Make each row length a multiple of 4 bytes, adding 0 padding at the end if needed. 3. Store rows starting with the bottom row of the image.
bool save_bmp(const char* path, const Canvas& canvas) {
    // 行の長さは、4バイトの倍数に切り上げる。幅が 320 なら 960 バイトで、ちょうど 4 の倍数だから詰め物はいらない
    // Round each row length up to a multiple of 4 bytes. A width of 320 uses 960 bytes, already a multiple of 4, so no padding is needed.
    const int row_bytes = (canvas.width * 3 + 3) / 4 * 4;
    // ファイルヘッダー（14バイト）と、画像の情報（40バイト）のあとから、色の数字が始まる
    // Color data starts after the file header (14 bytes) and image information (40 bytes).
    const int pixel_offset = 54;  
    const int file_size = pixel_offset + row_bytes * canvas.height;

    // ファイル全体を、バイトの並びとして作る。最初に全部 0 で埋めておくので、詰め物は何も書かなくても 0 になる
    // Build the whole file as a byte array. Fill it with 0 first, so padding is already 0 and does not need to be written.
    std::vector<uint8_t> bytes(file_size, 0);

    // ファイルヘッダー。先頭の2文字は "BM"
    // File header. The first two characters are "BM".
    bytes[0] = 'B';
    bytes[1] = 'M';
    write_int32(bytes, 2, file_size);
    write_int32(bytes, 10, pixel_offset);  // 色の数字が始まる位置 / The start of the color data.

    // 画像の情報（情報ヘッダー）。読むときに見た場所と、同じ場所に書く
    // Image information header. Write it at the same location used when reading.
    write_int32(bytes, 14, 40);  // この情報の長さ / The size of this information.
    write_int32(bytes, 18, canvas.width);
    // プラスなら、下の行から並んでいる
    // When this is positive, rows are stored starting at the bottom.
    write_int32(bytes, 22, canvas.height);  
    write_int16(bytes, 26, 1);  // 面の数。いつも 1 / The number of planes. Always 1.
    // 1ピクセルのビット数。24 ビットなら、青・緑・赤で3バイト
    // Bits per pixel. A 24-bit pixel uses 3 bytes: blue, green, and red.
    write_int16(bytes, 28, 24);  
    write_int32(bytes, 30, 0);  // 圧縮の種類。0 は圧縮なし / The compression type. 0 means no compression.
    write_int32(bytes, 34, row_bytes * canvas.height);  // 色の数字の全体の長さ / The total size of the color data.

    for (int row = 0; row < canvas.height; row++) {
        // ファイルの最初の行が、画像の一番下。画像は上の行から並んでいるので、下から取り出す
        // The first file row is the bottom row of the image. Since rows are arranged from top to bottom in memory, read them in reverse order.
        const int y = canvas.height - 1 - row;
        const int line_start = pixel_offset + row * row_bytes;
        for (int x = 0; x < canvas.width; x++) {
            const Color color = canvas.pixels[y * canvas.width + x];
            const int i = line_start + x * 3;
            bytes[i] = color.b;  // ファイルの中は、青、緑、赤の順 / Store file colors in blue, green, red order.
            bytes[i + 1] = color.g;
            bytes[i + 2] = color.r;
        }
    }

    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), file_size);
    if (!file) {
        std::printf("cannot write: %s\n", path);
        return false;
    }
    return true;
}

// 操作
//   W / A / S / D … 前・左・後ろ・右へ歩く
//   マウスの左ボタンを押しながらドラッグ、または矢印キー … 見回す
//   Q / E … レンズを小さく / 大きく（ボケを減らす / 増やす）
//   Z / X … ピントを近く / 遠く
//   Esc … 終わる
// 構図が決まったら、カメラを動かさずに待つ。target_sample_count 回分を積んだところで、絵を BMP に保存して、描くのをやめる
// 保存先は、このプロジェクトのフォルダ（.sln のあるフォルダ）の zunda.bmp
// もっと細かく描きたいときは、下の Canvas の数字（幅・高さ・拡大率）を大きくする。例：Canvas canvas(960, 540, 1)。そのぶん時間がかかる
// 三角形が数千枚あると、1回分を描くだけでも時間がかかる。上にある「Debug」を「Release」に切り替えて動かす
// それでも重いときは、Canvas の数字を小さくする。例：Canvas canvas(160, 90, 8)。1回分を描く時間が、およそ4分の1になる
// Controls: W / A / S / D walk forward / left / back / right. Drag while holding the left mouse button, or use the arrow keys, to look around. Q / E decrease / increase the lens radius (less / more blur). Z / X focus closer / farther away. Esc exits. After choosing a composition, keep the camera still and wait. When target_sample_count samples are accumulated, save a BMP and stop drawing. It is saved as zunda.bmp in the project folder (where the .sln is). Increase Canvas width, height, and scale for more detail, for example Canvas canvas(960, 540, 1), which takes longer. For thousands of triangles, switch Debug to Release. If it is still slow, lower the Canvas values, for example Canvas canvas(160, 90, 8), which takes about one quarter as long per sample.
int main() {
    Canvas canvas(320, 180, 4);  // 320×180 の絵を、4倍に拡大して表示する / Display a 320x180 image enlarged 4 times.

    const float width = static_cast<float>(canvas.width);
    const float height = static_cast<float>(canvas.height);
    const float aspect = width / height;  // 画面の縦横比。320 ÷ 180 / The screen aspect ratio: 320 / 180.

    // true にすると、画面の左上に確かめ用の帯が出る。ガンマ補正の確かめに使う
    // When true, show test bands in the top-left corner of the screen. Use them to check gamma correction.
    const bool show_bands = false;

    // true にすると、場面は描かずに、確かめ用の絵（左上の角だけ真っ赤、あとは暗いグレー）を test.bmp に保存して終わる
    // 保存した絵を開いて、左上が赤なら、赤と青の並べ方は合っている
    // When true, do not draw the scene. Save a test image (bright red only in the top-left corner, dark gray elsewhere) to test.bmp, then exit. Open it; if the top-left corner is red, the red and blue order is correct.
    const bool save_test_image = false;

    if (save_test_image) {
        for (int y = 0; y < canvas.height; y++) {
            for (int x = 0; x < canvas.width; x++) {
                if (x < 32 && y < 32) {
                    set_pixel(canvas, x, y, Color{255, 0, 0});
                } else {
                    set_pixel(canvas, x, y, Color{64, 64, 64});
                }
            }
        }
        if (save_bmp("test.bmp", canvas)) {
            std::printf("saved test.bmp\n");
        }
        return 0;
    }

    // 場面を組み立てる。ここで球と三角形が並ぶ。確かめ用の表示（show_barycentric）のときは、三角形が1枚だけの場面にする
    // Build the scene with spheres and triangles. In the test view (show_barycentric), use a scene with only one triangle.
    if (show_barycentric) {
        make_one_triangle();
    } else {
        make_scene();
    }

    // カメラ。ずんだもんが決めた構図。少し低い位置から、わずかに見下ろす。視野角は 60 度
    // ピントの距離 6.5 は、主役のずんだ餅まで。レンズの半径 0.08 で、手前の枝豆と奥のものが、やわらかくボケる
    // Camera composition chosen by Zundamon: slightly below the scene and looking down a little. Field of view is 60 degrees. Focus distance 6.5 reaches the main zunda mochi. A lens radius of 0.08 softly blurs the edamame in front and objects behind it.
    Camera camera = {Vec3{0.0f, 0.9f, -1.5f}, 0.0f, 0.06f, to_radians(60.0f), 6.5f, 0.08f};

    // 前のフレームのカメラ。絵を積み上げている間に、カメラが変わったかを調べるために覚えておく
    // The camera from the previous frame. Keep it to check whether the camera changed while samples were accumulating.
    Camera previous_camera = camera;

    // 歩く速さ（1秒あたりに進む距離）
    // Walking speed (distance traveled per second)
    const float walk_speed = 2.0f;

    // 見回す速さ。マウスは、画面の上で1ピクセル動いたときに回る角度（ラジアン）。矢印キーは、1秒あたりに回る角度（ラジアン）
    // Look speed. For the mouse, this is the angle (in radians) for each pixel of movement on screen. For the arrow keys, it is the angle (in radians) per second.
    const float mouse_sensitivity = 0.003f;
    const float key_turn_speed = 1.0f;

    // 上下に見回せる限り。真上や真下（90 度）まで向くと、右の向きが決まらなくなる。その少し手前で止める
    // Limit how far the camera can look up or down. At 90 degrees, straight up or down, the right direction is undefined; stop just before that.
    const float max_pitch = to_radians(89.0f);

    // ピントの距離とレンズの半径が、キーを押している間に変わる速さ（1秒あたり）と、変えられる範囲
    // The change speed (per second) and range for focus distance and lens radius while keys are held.
    const float focus_speed = 3.0f;
    const float min_focus_distance = 0.5f;
    const float max_focus_distance = 30.0f;
    const float lens_speed = 0.3f;
    const float max_lens_radius = 1.0f;

    // 色の合計。ピクセルごとに1つ持ち、毎フレーム、新しい1回分を足していく
    // The color sum. Keep one per pixel and add one new sample each frame.
    std::vector<Vec3> sum(canvas.width * canvas.height, Vec3{0.0f, 0.0f, 0.0f});

    // 何回分を足したか。全部のピクセルで同じ回数なので、1つだけ持てばよい
    // How many samples have been added. All pixels use the same count, so one value is enough.
    int sample_count = 0;

    // 何回分を積んだら、描くのをやめて保存するか。多いほどなめらかな絵になるが、そのぶん時間がかかる
    // How many samples to add before stopping and saving. More samples make a smoother image but take longer.
    const int target_sample_count = 1000;

    // 保存先。F5 で動かしたときの作業フォルダ（プロジェクトのフォルダ）に作られる
    // The output file path. The file is created in the working folder (the project folder) when run with F5.
    const char* output_path = "zunda.bmp";

    // 保存したか。カメラが動いて積み直しになったら、false に戻す
    // Whether the image was saved. Set this to false when camera movement restarts accumulation.
    bool is_saved = false;

    // 積み始めた時刻（秒）。保存までにかかった時間を知らせるために覚えておく
    // The time accumulation started, in seconds. Keep it to report how long saving took.
    float render_start_time = 0.0f;

    std::printf("W/A/S/D: walk   left-button drag or arrow keys: look around\n");
    std::printf("Q/E: smaller/larger lens (less/more blur)   Z/X: focus nearer/farther   Esc: quit\n");
    std::printf("Keep the camera still: after %d samples, the picture is saved to %s (in the project folder)\n", target_sample_count, output_path);
    std::printf("Tip: switch Debug to Release (top of Visual Studio), or it takes very long\n");

    while (canvas.update()) {
        // Esc キーで終わる
        // Press Esc to exit.
        if (canvas.is_key_down(key_escape)) {
            break;
        }

        // 1フレームの時間。動く量にこれを掛けて、PC の速さに関係なく同じ速さで動かす
        // 窓を動かしたときなどに、時間が長く止まることがある。止まったあとに一気に飛ばないよう、0.1 秒で止める
        // Time for one frame. Multiply movement by this so it moves at the same speed regardless of the PC's speed.
        // Time can pause for a long time, for example when moving the window. Cap it at 0.1 seconds so the character does not jump ahead after the pause.
        const float dt = std::min(canvas.delta_time, 0.1f);

        // マウスで見回す。左ボタンを押している間だけ（ドラッグ）
        // マウスを右へ動かす（dx がプラス）と、ヨーが増えて、右を向く
        // マウスを下へ動かす（dy がプラス）と、ピッチが増えて、下を向く。画面の y は下向きなので、そのまま足してよい
        // Look around with the mouse while holding the left button. Moving right (positive dx) increases yaw and turns right. Moving down (positive dy) increases pitch and looks down. Screen y points down, so add it as is.
        if (canvas.is_mouse_down(0)) {
            camera.yaw += canvas.mouse_dx * mouse_sensitivity;
            camera.pitch += canvas.mouse_dy * mouse_sensitivity;
        }

        // 矢印キーでも見回せる。マウスと違って、一定の速さで回る
        // You can also look around with the arrow keys. Unlike the mouse, they turn at a constant speed.
        if (canvas.is_key_down(key_right)) {
            camera.yaw += key_turn_speed * dt;
        }
        if (canvas.is_key_down(key_left)) {
            camera.yaw -= key_turn_speed * dt;
        }
        if (canvas.is_key_down(key_down)) {
            camera.pitch += key_turn_speed * dt;
        }
        if (canvas.is_key_down(key_up)) {
            camera.pitch -= key_turn_speed * dt;
        }

        // 真上と真下の手前で止める
        // Stop just before looking straight up or down.
        camera.pitch = std::clamp(camera.pitch, -max_pitch, max_pitch);

        // 歩く向きは、ヨーだけから作る。ピッチは使わない。上を向いたまま歩いても、空へ飛んでいかない
        // ヨーが 0 のとき、前は +Z（奥）、右は +X。ヨーが増えて右を向くと、前は +X のほうへ、右は -Z のほうへ回る
        // Build the walking direction from yaw only. Do not use pitch, so looking up while walking does not send the character into the sky.
        // At yaw 0, forward is +Z (away) and right is +X. As yaw increases and turns right, forward turns toward +X and right turns toward -Z.
        const Vec3 walk_forward = {std::sin(camera.yaw), 0.0f, std::cos(camera.yaw)};
        const Vec3 walk_right = {std::cos(camera.yaw), 0.0f, -std::sin(camera.yaw)};
        if (canvas.is_key_down('W')) {
            camera.position = camera.position + walk_forward * (walk_speed * dt);
        }
        if (canvas.is_key_down('S')) {
            camera.position = camera.position - walk_forward * (walk_speed * dt);
        }
        if (canvas.is_key_down('D')) {
            camera.position = camera.position + walk_right * (walk_speed * dt);
        }
        if (canvas.is_key_down('A')) {
            camera.position = camera.position - walk_right * (walk_speed * dt);
        }

        // ピントの距離とレンズの半径を変える。決めた範囲の外には出ない
        // ピントの距離が 0 になると、ねらう点がカメラの位置と重なって、光線の向きが決まらない。レンズの半径は、マイナスにならない
        // Change the focus distance and lens radius, keeping them within the chosen ranges. If focus distance is 0, the target point is at the camera and the ray direction cannot be set. Lens radius must not be negative.
        if (canvas.is_key_down('X')) {
            camera.focus_distance += focus_speed * dt;
        }
        if (canvas.is_key_down('Z')) {
            camera.focus_distance -= focus_speed * dt;
        }
        if (canvas.is_key_down('E')) {
            camera.lens_radius += lens_speed * dt;
        }
        if (canvas.is_key_down('Q')) {
            camera.lens_radius -= lens_speed * dt;
        }
        camera.focus_distance = std::clamp(camera.focus_distance, min_focus_distance, max_focus_distance);
        camera.lens_radius = std::clamp(camera.lens_radius, 0.0f, max_lens_radius);

        // カメラが変わったら、積み上げた絵はもう古い。前のカメラから見た絵を捨てて、最初からやり直す
        // 位置や向きだけでなく、ピントやレンズが変わっても、絵は変わる。だから、カメラの値が1つでも違えば、やり直す
        // When the camera changes, the accumulated image is outdated. Discard it and start over. Focus and lens settings also change the image, so restart if any camera value changes.
        const bool camera_moved = !same_camera(camera, previous_camera);
        previous_camera = camera;
        if (camera_moved) {
            std::fill(sum.begin(), sum.end(), Vec3{0.0f, 0.0f, 0.0f});
            sample_count = 0;
            // 積み直しになったので、また目標まで積んだら保存する
            // Accumulation restarted, so save again after reaching the target count.
            is_saved = false;  
            render_start_time = canvas.time;
        }

        if (sample_count < target_sample_count) {
            // 今回の1回分を描き始めた時刻。描き終わったあとに、かかった時間を知らせるために覚えておく
            // The time this sample started drawing. Keep it so the elapsed time can be reported when drawing ends.
            const auto sample_start = std::chrono::steady_clock::now();
            sample_count++;

            // 毎フレーム、カメラの向きから前・右・上の矢印を作り直す。ピクセルごとに作り直すと無駄なので、ループの外で1回だけ
            // Rebuild the forward, right, and up arrows from the camera direction each frame. Do it once outside the pixel loop to avoid repeating the work for every pixel.
            const Axes axes = make_axes(camera);

            for (int y = 0; y < canvas.height; y++) {
                for (int x = 0; x < canvas.width; x++) {
                    // ピクセルの中のランダムな位置を通る光線を作る
                    // 毎フレーム位置が変わるので、ピクセルの中のいろいろな場所を調べることになる
                    // Make a ray through a random position inside the pixel. The position changes every frame, so we sample different places inside the pixel.
                    const float px = static_cast<float>(x) + random_float();
                    const float py = static_cast<float>(y) + random_float();

                    // ピクセルの位置を、画面の左端が -1・右端が 1 になる数に直す
                    // Convert the pixel position to a value where the left edge is -1 and the right edge is 1.
                    const float u = px / width * 2.0f - 1.0f;

                    // 縦も、下端が -1・上端が 1 に直す。画面の y は下向きだが、世界の +Y は上向き。だから符号をひっくり返す
                    // Convert vertical position too, with -1 at the bottom and 1 at the top. Screen y points down, but world +Y points up, so flip the sign.
                    const float v = 1.0f - py / height * 2.0f;

                    const Ray ray = make_ray(camera, axes, aspect, u, v);

                    // 今回の1回分を、合計に足す
                    // Add this sample to the sum.
                    const int i = y * canvas.width + x;
                    sum[i] = sum[i] + trace(ray, 0);

                    // 表示するのは、合計ではなく平均。合計を、足した回数で割る
                    // Show the average, not the sum. Divide the sum by the sample count.
                    Vec3 average = sum[i] * (1.0f / static_cast<float>(sample_count));
                    if (show_bands) {
                        average = gray_bands(x, y, average);
                    }
                    set_pixel(canvas, x, y, to_color(average));
                }
            }

            // 待っている間の目安。1回分を描くのにかかった時間（ミリ秒）を、最初の10回は毎回、そのあとは100回分ごとに知らせる
            // 三角形が増えると、この時間が増える
            // Progress indicator while waiting. Report the time for one sample in milliseconds on each of the first 10 samples, then every 100 samples. This time grows as triangles are added.
            const float sample_ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - sample_start).count();
            if (sample_count <= 10 || sample_count % 100 == 0) {
                std::printf("%d / %d samples (this one took %.0f ms)\n", sample_count, target_sample_count, sample_ms);
            }
        } else {
            // 目標の回数まで積んだ。絵は、ここまでの平均のまま変わらない。保存は1回だけ
            // The target sample count is reached. Keep showing the average so far, and save only once.
            if (!is_saved) {
                if (save_bmp(output_path, canvas)) {
                    std::printf("saved %s (%d samples, %.1f seconds)\n", output_path, sample_count, canvas.time - render_start_time);
                }
                is_saved = true;
            }

            // もう描くものはない。CPU を休ませる
            // Nothing else to draw. Let the CPU rest.
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }

        canvas.present();
    }
}
