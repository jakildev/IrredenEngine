"""Execute both SDF box interval solvers against an independent world-ray oracle.

The interval is surface geometry; its quantized integer depth is not. These
controls protect that distinction without blessing current floor-shadow edges.

At an exact cardinal yaw every slab bound of a scaled box is a multiple of one
half, so `findSurfaceDepth` is held to an integer oracle there: no tolerance,
and a ray that enters and leaves at one depth is a hit.
"""

import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from shader_contract_helpers import extract_function, replace_once

ROOT = Path(__file__).resolve().parents[2]
COMPILER = shutil.which("c++")

PREAMBLE = r"""
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>
using std::min;
using std::max;
using std::abs;
struct ivec2 { int x,y; };
struct vec3 { float x,y,z; vec3()=default;
    vec3(float a,float b,float c): x(a),y(b),z(c) {} };
"""

CASES = r"""
struct Hit { bool valid; double entry,exit; int face; };
Hit intersect(const double *origin,const double *direction,const double *half) {
    Hit h{true,-1.e30,1.e30,-1};
    for(int axis=0;axis<3;++axis) {
        if(std::abs(direction[axis])<1.e-12) {
            if(std::abs(origin[axis])>half[axis]) return {false,0,0,-1};
            continue;
        }
        double a=(-half[axis]-origin[axis])/direction[axis];
        double b=( half[axis]-origin[axis])/direction[axis];
        int face=2*axis+(direction[axis]<0 ? 1 : 0);
        if(a>b) std::swap(a,b);
        if(a>h.entry) {h.entry=a;h.face=face;}
        h.exit=std::min(h.exit,b);
    }
    h.valid=h.entry<=h.exit;
    return h;
}
int main() {
    int hits=0,misses=0,normals=0;
    double maxError=0;
    for(int density:{1,2,4,8}) for(int step=0;step<32;++step)
    for(double perturb:{-0.00001,0.0,0.00001}) {
        const double yaw=step*std::acos(-1.0)/16+perturb;
        const double c=std::cos(yaw),s=std::sin(yaw);
        for(double phase:{0.0,1.0})
        for(int x=-12;x<=12;++x) for(int y=-12;y<=12;++y) {
            // Screen-right and screen-down bases, then inverse camera rotation.
            const double sx=x+.375*phase,sy=y-.125*phase;
            const double view[]={-sx/2.0-sy/6.0,sx/2.0-sy/6.0,sy/3.0};
            const double origin[]={c*view[0]-s*view[1],s*view[0]+c*view[1],view[2]};
            const double direction[]={(c-s)/3.0,(s+c)/3.0,1.0/3.0};
            const vec3 ext{1.37f*density,2.19f*density,0.83f*density};
            const double half[]={ext.x,ext.y,ext.z};
            const Hit expected=intersect(origin,direction,half);
            float entry=0,exit=0;
            vec3 normal;
            const bool actual=boxSurfaceIntervalYaw(float(sx),float(sy),ext,
                float(c),float(s),entry,exit,normal);
            if(actual!=expected.valid) return 1;
            if(!actual) {++misses;continue;}
            ++hits;normals|=1<<expected.face;
            const double error=std::max(
                std::abs(entry-expected.entry),std::abs(exit-expected.exit));
            maxError=std::max(maxError,error);
            if(error>2.e-4) return 2;
            // Exact entry lies on a face and inside every other slab.
            bool boundary=false;
            for(int axis=0;axis<3;++axis) {
                const double position=origin[axis]+direction[axis]*entry;
                if(std::abs(position)>half[axis]+2.e-4) return 3;
                boundary|=std::abs(std::abs(position)-half[axis])<2.e-4;
            }
            if(!boundary) return 4;
            const float components[]={normal.x,normal.y,normal.z};
            for(int axis=0;axis<3;++axis) {
                const double wanted=expected.face/2==axis ?
                    (expected.face%2 ? 1.0 : -1.0) : 0.0;
                if(components[axis]!=wanted) return 10;
            }
            // The integer producer wrapper must preserve the shared interval.
            float integerEntry,integerExit,sharedEntry,sharedExit;
            const bool integerHit=boxSlabIntersectYaw({x,y},ext,float(c),float(s),
                integerEntry,integerExit);
            const bool sharedHit=boxSurfaceIntervalYaw(float(x),float(y),ext,
                float(c),float(s),sharedEntry,sharedExit,normal);
            if(integerHit!=sharedHit || (integerHit &&
               (integerEntry!=sharedEntry || integerExit!=sharedExit))) return 11;
        }
    }
    // Yaw can expose both X/Y polarities, but never the underside (+Z).
    if(hits==0 || misses==0 || normals!=31) return 5;
    for(int axis=0;axis<3;++axis) {
        const vec3 ext=axis==0 ? vec3(1,1,1) :
            (axis==1 ? vec3(2,1,1) : vec3(2,2,1));
        float entry,exit;vec3 normal;
        if(!boxSurfaceIntervalYaw(0,0,ext,1,0,entry,exit,normal)) return 12;
        const float components[]={normal.x,normal.y,normal.z};
        for(int component=0;component<3;++component)
            if(components[component]!=(component==axis ? -1.f : 0.f)) return 12;
    }
    for(int density:{1,2,4,8}) {
        float a,ae,b,be;
        if(!boxSlabIntersectYaw({0,0},{density+.1f,5.f*density,6.f*density},1,0,a,ae)
        || !boxSlabIntersectYaw({0,0},{5.f*density,density+.2f,6.f*density},1,0,b,be)) return 6;
        // The same stored source depth describes distinct X/Y entry planes.
        if(stableCeilToInt(a)!=stableCeilToInt(b) || std::abs(a-b)<.2f) return 7;
        for(int slot=0;slot<3;++slot) {
            if(encodeDepthWithFace(stableCeilToInt(a),slot,0)
            != encodeDepthWithFace(stableCeilToInt(b),slot,0)) return 9;
        }
        if(std::abs(a/3.0/density-(-1.0-.1/density))>1.e-6
        || std::abs(b/3.0/density-(-1.0-.2/density))>1.e-6) return 8;
    }
    std::printf("rays=%d hits=%d misses=%d normal_mask=%d max_depth_error=%.9g alias_pairs=4\n",
        hits+misses,hits,misses,normals,maxError);
    return 0;
}
"""

CARDINAL_PREAMBLE = r"""
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <initializer_list>
using std::min;
using std::max;
using std::abs;
using uint = unsigned;
struct ivec2 { int x,y; };
struct vec2 { float x,y; vec2(int a,int b): x(float(a)),y(float(b)) {} };
struct vec3 { float x,y,z; vec3()=default;
    explicit vec3(float a): x(a),y(a),z(a) {}
    vec3(float a,float b,float c): x(a),y(b),z(c) {} };
struct vec4 { float x,y,z,w; };
vec3 operator+(vec3 a,vec3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
vec3 operator-(vec3 a,vec3 b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
vec3 operator*(vec3 a,float b) { return {a.x*b,a.y*b,a.z*b}; }
vec3 abs(vec3 a) { return {abs(a.x),abs(a.y),abs(a.z)}; }
template<class V> vec3 xyz(V v) { return {v.x,v.y,v.z}; }
template<class V> vec3 yxz(V v) { return {v.y,v.x,v.z}; }
const uint FLAG_HOLLOW=1u;
const uint SHAPE_BOX=0u,SHAPE_SPHERE=1u,SHAPE_CYLINDER=2u,SHAPE_ELLIPSOID=3u;
// The dispatcher's other shapes; a box that reaches one fails the oracle.
template<class... A> int sphereDepthIntersect(A...) { return -99999; }
template<class... A> int cylinderDepthIntersect(A...) { return -99999; }
template<class... A> int ellipsoidDepthIntersect(A...) { return -99999; }
template<class... A> int ellipsoidDepthIntersectYaw(A...) { return -99999; }
template<class... A> int generalDepthSearch(A...) { return -99999; }
template<class... A> int generalDepthSearchYaw(A...) { return -99999; }
"""

CARDINAL_CASES = r"""
// First integer depth whose sample is inside the box grown by half a cell.
// Six times the view position is integral, a quarter turn permutes and
// negates it, and the size is integral, so every comparison is exact. A
// hollow box shares the entry surface: its cavity starts three depths in.
bool oracle(int x,int y,int c,int s,const int *size,int &depth) {
    const int reach=3*(size[0]+size[1]+size[2]+3);
    for(depth=-reach;depth<=reach;++depth) {
        const int view[]={2*depth-3*x-y,2*depth+3*x-y,2*(depth+y)};
        const int local[]={c*view[0]-s*view[1],s*view[0]+c*view[1],view[2]};
        bool inside=true;
        for(int axis=0;axis<3;++axis)
            inside&=std::abs(local[axis])<=3*(size[axis]+1);
        if(inside) return true;
    }
    return false;
}
int main() {
    const int cells[][3]={{7,7,7},{9,4,6},{3,8,5}};
    const int turns[][2]={{1,0},{0,1},{-1,0},{0,-1}};
    long hits=0,misses=0,dropped[4]={0,0,0,0},wrong[4]={0,0,0,0};
    for(const auto &box:cells) for(int sub:{2,4,8}) {
        const int size[]={(box[0]-1)*sub,(box[1]-1)*sub,(box[2]-1)*sub};
        const vec4 params{float(size[0]),float(size[1]),float(size[2]),0.f};
        const int ix=(size[0]+size[1])/2+3,iy=ix+size[2]+3;
        for(int turn=0;turn<4;++turn)
        for(int x=-ix;x<=ix;++x) for(int y=-iy;y<=iy;++y) {
            const int c=turns[turn][0],s=turns[turn][1];
            int expected;
            const bool hit=oracle(x,y,c,s,size,expected);
            hit ? ++hits : ++misses;
            for(uint flags:{0u,FLAG_HOLLOW}) {
                const int actual=findSurfaceDepth({x,y},SHAPE_BOX,params,flags,
                    float(iy),float(c),float(s));
                if(hit && actual==kInvalidDepth) ++dropped[turn];
                else if(actual!=(hit ? expected : kInvalidDepth)) ++wrong[turn];
            }
        }
    }
    // A pose beside a cardinal keeps the yaw solver.
    const vec4 params{24.f,12.f,20.f,0.f};
    long beside=0;
    for(int turn=0;turn<4;++turn) for(float tilt:{-1.e-3f,1.e-3f})
    for(int x=-24;x<=24;++x) for(int y=-48;y<=48;++y) {
        const float c=turns[turn][0]-tilt*turns[turn][1];
        const float s=turns[turn][1]+tilt*turns[turn][0];
        beside+=findSurfaceDepth({x,y},SHAPE_BOX,params,0u,48.f,c,s)
            !=boxDepthIntersectYaw({x,y},xyz(params)*0.5f,false,c,s);
    }
    long failures=beside;
    for(int turn=0;turn<4;++turn) failures+=dropped[turn]+wrong[turn];
    std::printf("cardinal hits=%ld misses=%ld dropped=%ld/%ld/%ld/%ld "
        "wrong=%ld/%ld/%ld/%ld beside=%ld\n",hits,misses,
        dropped[0],dropped[1],dropped[2],dropped[3],
        wrong[0],wrong[1],wrong[2],wrong[3],beside);
    if(hits==0 || misses==0) return 2;
    return failures ? 1 : 0;
}
"""


def lift_box_dispatch(suffix, directory):
    """`findSurfaceDepth` and everything its box route calls, as C++."""
    shaders = ROOT / "engine/render/src/shaders" / directory
    body = (shaders / f"c_shapes_to_trixel_body.{suffix}").read_text()
    sdf = (shaders / f"ir_sdf_common.{suffix}").read_text()
    iso = (shaders / f"ir_iso_common.{suffix}").read_text()
    constants = (shaders / f"ir_constants.{suffix}").read_text()
    parts = []
    for name, source in (("kInvalidDepth", constants), ("kCeilBiasEpsilon", body),
                         ("kSdfBiasEpsilon", body)):
        parts.append(re.search(
            r"(?:const|constant) (?:int|float) " + name + r" = [^;]+;", source).group())
    for source, names in (
            (iso, ("isoPositionToPos3D", "isoPixelToPos3D", "isoToLocal3D")),
            (sdf, ("sdfBox", "slabFromLinear", "boxSurfaceIntervalYaw")),
            (body, ("stableCeilToInt", "boxSlabIntersect", "boxSlabIntersectYaw",
                    "viewToLocalYaw", "boxDepthIntersect", "boxDepthIntersectYaw",
                    "findSurfaceDepth"))):
        parts.extend(extract_function(source, name) for name in names)
    lifted = "\n".join(parts)
    lifted = re.sub(r"out (float|vec3) (\w+)", r"\1& \2", lifted)
    lifted = lifted.replace("thread ", "").replace("constant ", "const ")
    lifted = re.sub(r"\bfloat([234])\b", r"vec\1", lifted)
    lifted = re.sub(r"\bint2\b", "ivec2", lifted)
    return re.sub(r"\b(\w+)\.(xyz|yxz)\b", r"\2(\1)", lifted)


@unittest.skipUnless(COMPILER, "SDF surface controls require a C++ compiler")
class SdfSurfaceContractTest(unittest.TestCase):
    def test_cardinal_raster_lattice_offset_rounds_odd_subdivisions_up(self):
        expected = {1: 2, 2: 3, 3: 5, 4: 6, 5: 8, 8: 12}
        for suffix, directory in (("glsl", ""), ("metal", "metal/")):
            path = (ROOT / "engine/render/src/shaders" / directory /
                    f"ir_iso_common.{suffix}")
            function = extract_function(
                path.read_text(), "cardinalRasterLatticeDepthOffset")
            function = function.replace("inline ", "")
            checks = "\n".join(
                f"if(cardinalRasterLatticeDepthOffset({sub})!={offset}) return {sub};"
                for sub, offset in expected.items())
            with (
                self.subTest(backend=suffix),
                tempfile.TemporaryDirectory() as tmp,
            ):
                cpp, binary = Path(tmp) / "offset.cpp", Path(tmp) / "offset"
                cpp.write_text(function + "\nint main(){\n" + checks + "\nreturn 0;\n}")
                build = subprocess.run(
                    [COMPILER, "-std=c++17", str(cpp), "-o", str(binary)],
                    capture_output=True,
                    text=True,
                )
                self.assertEqual(build.returncode, 0, build.stderr)
                run = subprocess.run([str(binary)], capture_output=True, text=True)
                self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    def test_shader_intervals_and_lossy_depth(self):
        for suffix, directory in (("glsl", ""), ("metal", "metal/")):
            path = (ROOT / "engine/render/src/shaders" / directory /
                    f"c_shapes_to_trixel_body.{suffix}")
            source = path.read_text()
            epsilon = re.search(
                r"(?:const|constant) float kCeilBiasEpsilon = [^;]+;", source)
            self.assertIsNotNone(epsilon)
            functions = epsilon.group().replace("constant ", "const ") + "\n"
            functions += extract_function(source, "stableCeilToInt")
            sdf = (path.parent / f"ir_sdf_common.{suffix}").read_text()
            functions += "\n" + "\n".join(extract_function(sdf, name) for name in (
                "slabFromLinear", "boxSurfaceIntervalYaw"))
            functions += "\n" + extract_function(source, "boxSlabIntersectYaw")
            common = (path.parent / f"ir_iso_common.{suffix}").read_text()
            shift = re.search(r"(?:const|constant) int kDepthEncodeShift = \d+;", common)
            self.assertIsNotNone(shift)
            functions += "\n" + shift.group().replace("constant ", "const ")
            functions += "\n" + extract_function(common, "encodeDepthWithFace")
            functions = re.sub(r"out (float|vec3) (\w+)", r"\1& \2", functions)
            functions = functions.replace("thread ", "").replace("float3", "vec3")
            functions = functions.replace("int2", "ivec2")
            variants = {
                "production": functions,
                "wrong_yaw_polarity": functions.replace("yawS", "(-yawS)").replace(
                    "float (-yawS)", "float yawS"),
                "rounded_surface": functions.replace(
                    "dEntry = max(dxLo, max(dyLo, dzLo));",
                    "dEntry = ceil(max(dxLo, max(dyLo, dzLo)));"),
                "reversed_normal": functions.replace("ax > 0.0 ? -1.0 : 1.0",
                                                     "ax > 0.0 ? 1.0 : -1.0"),
                "quantized_fragment": functions.replace("float iX, float iY",
                                                        "int iX, int iY"),
                "wrong_parallel_slab": functions.replace(
                    "return false;", "dLo=-1e18; dHi=1e18; return true;", 1),
            }
            for name, body in variants.items():
                with (
                    self.subTest(backend=suffix, variant=name),
                    tempfile.TemporaryDirectory() as tmp,
                ):
                    if name != "production":
                        self.assertNotEqual(body, functions)
                    cpp, binary = Path(tmp) / "surface.cpp", Path(tmp) / "surface"
                    cpp.write_text(PREAMBLE + body + CASES)
                    build = subprocess.run([COMPILER, "-std=c++17", str(cpp), "-o", str(binary)],
                                           capture_output=True, text=True)
                    self.assertEqual(build.returncode, 0, build.stderr)
                    run = subprocess.run([str(binary)], capture_output=True, text=True)
                    if name == "production":
                        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
                        print(suffix, run.stdout.strip())
                    else:
                        self.assertIn(run.returncode, (1, 2, 3, 4, 10, 11, 12), name)

    def test_box_depth_is_exact_at_every_cardinal(self):
        for suffix, directory in (("glsl", ""), ("metal", "metal/")):
            production = lift_box_dispatch(suffix, directory)
            half_turn, quarter_turn = "if (yawS == 0.0)", "if (yawC == 0.0)"
            variants = {
                "production": production,
                "yaw_solver_at_cardinals": replace_once(
                    replace_once(production, half_turn, "if (yawZero)"),
                    quarter_turn, "if (false)"),
                "extents_not_swapped": replace_once(
                    production, "yxz(halfSize)", "halfSize"),
                "exact_solver_beside_cardinals": replace_once(
                    production, quarter_turn, "if (abs(yawC) < 0.01)"),
            }
            for name, body in variants.items():
                with (
                    self.subTest(backend=suffix, variant=name),
                    tempfile.TemporaryDirectory() as tmp,
                ):
                    cpp, binary = Path(tmp) / "cardinal.cpp", Path(tmp) / "cardinal"
                    cpp.write_text(CARDINAL_PREAMBLE + body + CARDINAL_CASES)
                    # Contraction off: the oracle grades the written arithmetic.
                    build = subprocess.run(
                        [COMPILER, "-std=c++17", "-O1", "-ffp-contract=off",
                         str(cpp), "-o", str(binary)],
                        capture_output=True, text=True)
                    self.assertEqual(build.returncode, 0, build.stderr)
                    run = subprocess.run([str(binary)], capture_output=True, text=True)
                    self.assertEqual(run.returncode, 0 if name == "production" else 1,
                                     name + ": " + run.stdout + run.stderr)
                    print(suffix, name, run.stdout.strip())


if __name__ == "__main__":
    unittest.main()
