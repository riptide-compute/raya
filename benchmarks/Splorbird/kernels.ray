// Splorbird prototype: the dart_vs_c kernels (tools/benchmarks/dart_vs_c in the monorepo), scalar + SIMD + objects.
// The release library: everything public so the patch module can reach it (a real patch loads into this library).
import 'raya:math' as math;
import 'raya:typed_data';

int kS32 = 0;
double kRnd() {
  kS32 = (kS32 * 1664525 + 1013904223) & 0xffffffff;
  return (kS32 >> 8) * (1.0 / 16777216.0);
}

int kS64 = 0;
int kRnd64() => kS64 = kS64 * 6364136223846793005 + 1442695040888963407;

// ---------------------------------------------------------------------------------------------------------------
// 1. 4x4 matrix multiply: out[i] = view * model[i], column-major, 1M transforms.
const kMatN = 1 << 20;
final kView = Float32List(16), kModel = Float32List(kMatN * 16), kMatOut = Float32List(kMatN * 16);
void kMatInit() {
  kS32 = 1;
  for (var i = 0; i < 16; i++) {
    kView[i] = kRnd();
  }
  for (var i = 0; i < kMatN * 16; i++) {
    kModel[i] = kRnd();
  }
}

double kMatSum() {
  var s = 0.0;
  for (var i = 0; i < kMatN; i += 4099) {
    s += kMatOut[i * 16 + 5];
  }
  return s;
}

@pragma('vm:never-inline')
double matScalar() {
  final v = kView, m = kModel, o = kMatOut;
  for (var i = 0; i < kMatN; i++) {
    final b = i * 16;
    for (var c = 0; c < 4; c++) {
      final k = b + c * 4;
      final m0 = m[k], m1 = m[k + 1], m2 = m[k + 2], m3 = m[k + 3];
      for (var r = 0; r < 4; r++) {
        o[k + r] = v[r] * m0 + v[4 + r] * m1 + v[8 + r] * m2 + v[12 + r] * m3;
      }
    }
  }
  return kMatSum();
}

@pragma('vm:never-inline')
double matSimd() {
  final v = Float32x4List.view(kView.buffer), m = Float32x4List.view(kModel.buffer);
  final o = Float32x4List.view(kMatOut.buffer);
  final v0 = v[0], v1 = v[1], v2 = v[2], v3 = v[3];
  for (var i = 0; i < kMatN * 4; i++) {
    final c = m[i];
    o[i] = v0 * c.shuffle(Float32x4.xxxx) +
        v1 * c.shuffle(Float32x4.yyyy) +
        v2 * c.shuffle(Float32x4.zzzz) +
        v3 * c.shuffle(Float32x4.wwww);
  }
  return kMatSum();
}

// 2. Particle integration, 1M particles, 10 steps per run, SoA and AoS. State carries over between runs.
const kPN = 1 << 20, kPSteps = 10;
const kDt = 1.0 / 60.0, kG = -9.81;
final kPx = Float32List(kPN), kPy = Float32List(kPN), kPz = Float32List(kPN);
final kVx = Float32List(kPN), kVy = Float32List(kPN), kVz = Float32List(kPN);
final kAos = Float32List(kPN * 8); // x y z _ vx vy vz _
final kObjs = <Particle>[];

final class Particle {
  double x, y, z, vx, vy, vz;
  Particle(this.x, this.y, this.z, this.vx, this.vy, this.vz);
}

void kParticlesInit() {
  kS32 = 2;
  for (var i = 0; i < kPN; i++) {
    kPx[i] = kRnd();
    kPy[i] = kRnd() * 10;
    kPz[i] = kRnd();
    kVx[i] = kRnd() - 0.5;
    kVy[i] = kRnd();
    kVz[i] = kRnd() - 0.5;
  }
}

void kAosInit() {
  kParticlesInit();
  for (var i = 0; i < kPN; i++) {
    kAos[i * 8] = kPx[i];
    kAos[i * 8 + 1] = kPy[i];
    kAos[i * 8 + 2] = kPz[i];
    kAos[i * 8 + 4] = kVx[i];
    kAos[i * 8 + 5] = kVy[i];
    kAos[i * 8 + 6] = kVz[i];
  }
}

void kObjsInit() {
  kParticlesInit();
  kObjs.clear();
  for (var i = 0; i < kPN; i++) {
    kObjs.add(Particle(kPx[i], kPy[i], kPz[i], kVx[i], kVy[i], kVz[i]));
  }
}

double kSoaSum() {
  var s = 0.0;
  for (var i = 0; i < kPN; i += 1031) {
    s += kPx[i] + kPy[i] + kPz[i];
  }
  return s;
}

double kAosSum() {
  var s = 0.0;
  for (var i = 0; i < kPN; i += 1031) {
    s += kAos[i * 8] + kAos[i * 8 + 1] + kAos[i * 8 + 2];
  }
  return s;
}

@pragma('vm:never-inline')
double soaScalar() {
  final px = kPx, py = kPy, pz = kPz, vx = kVx, vy = kVy, vz = kVz;
  for (var s = 0; s < kPSteps; s++) {
    for (var i = 0; i < kPN; i++) {
      var nvy = vy[i] + kG * kDt;
      px[i] += vx[i] * kDt;
      var y = py[i] + nvy * kDt;
      pz[i] += vz[i] * kDt;
      if (y < 0) {
        y = -y;
        nvy = -nvy * 0.5;
      }
      py[i] = y;
      vy[i] = nvy;
    }
  }
  return kSoaSum();
}

@pragma('vm:never-inline')
double soaSimd() {
  final px = Float32x4List.view(kPx.buffer), py = Float32x4List.view(kPy.buffer), pz = Float32x4List.view(kPz.buffer);
  final vx = Float32x4List.view(kVx.buffer), vy = Float32x4List.view(kVy.buffer), vz = Float32x4List.view(kVz.buffer);
  final dt = Float32x4.splat(kDt), gdt = Float32x4.splat(kG * kDt), zero = Float32x4.zero();
  final half = Float32x4.splat(-0.5);
  for (var s = 0; s < kPSteps; s++) {
    for (var i = 0; i < kPN ~/ 4; i++) {
      var nvy = vy[i] + gdt;
      px[i] += vx[i] * dt;
      var y = py[i] + nvy * dt;
      pz[i] += vz[i] * dt;
      final under = y.lessThan(zero);
      py[i] = under.select(-y, y);
      vy[i] = under.select(nvy * half, nvy);
    }
  }
  return kSoaSum();
}

@pragma('vm:never-inline')
double aosScalar() {
  final a = kAos;
  for (var s = 0; s < kPSteps; s++) {
    for (var i = 0; i < kPN; i++) {
      final b = i * 8;
      var nvy = a[b + 5] + kG * kDt;
      a[b] += a[b + 4] * kDt;
      var y = a[b + 1] + nvy * kDt;
      a[b + 2] += a[b + 6] * kDt;
      if (y < 0) {
        y = -y;
        nvy = -nvy * 0.5;
      }
      a[b + 1] = y;
      a[b + 5] = nvy;
    }
  }
  return kAosSum();
}

@pragma('vm:never-inline')
double aosSimd() {
  final a = Float32x4List.view(kAos.buffer);
  final dt = Float32x4.splat(kDt), gdt = Float32x4(0, kG * kDt, 0, 0);
  for (var s = 0; s < kPSteps; s++) {
    for (var i = 0; i < kPN; i++) {
      var v = a[2 * i + 1] + gdt;
      var p = a[2 * i] + v * dt;
      if (p.y < 0) {
        p = p.withY(-p.y);
        v = v.withY(-v.y * 0.5);
      }
      a[2 * i] = p;
      a[2 * i + 1] = v;
    }
  }
  return kAosSum();
}

@pragma('vm:never-inline')
double aosObjects() {
  final l = kObjs;
  for (var s = 0; s < kPSteps; s++) {
    for (var i = 0; i < l.length; i++) {
      final p = l[i];
      var nvy = p.vy + kG * kDt;
      p.x += p.vx * kDt;
      var y = p.y + nvy * kDt;
      p.z += p.vz * kDt;
      if (y < 0) {
        y = -y;
        nvy = -nvy * 0.5;
      }
      p.y = y;
      p.vy = nvy;
    }
  }
  var s = 0.0;
  for (var i = 0; i < kPN; i += 1031) {
    s += l[i].x + l[i].y + l[i].z;
  }
  return s;
}

// 3. Quaternion slerp batch: 1M pairs, float32 storage, double math.
const kQN = 1 << 20;
final kQa = Float32List(kQN * 4), kQb = Float32List(kQN * 4), kQt = Float32List(kQN), kQo = Float32List(kQN * 4);
void kQuatInit() {
  kS32 = 3;
  for (var i = 0; i < kQN; i++) {
    for (final q in [kQa, kQb]) {
      final x = kRnd() - 0.5, y = kRnd() - 0.5, z = kRnd() - 0.5, w = kRnd() - 0.5;
      final l = math.sqrt(x * x + y * y + z * z + w * w);
      q[i * 4] = x / l;
      q[i * 4 + 1] = y / l;
      q[i * 4 + 2] = z / l;
      q[i * 4 + 3] = w / l;
    }
    kQt[i] = kRnd();
  }
}

double kQuatSum() {
  var s = 0.0;
  for (var i = 0; i < kQN; i += 1009) {
    s += kQo[i * 4] + kQo[i * 4 + 3];
  }
  return s;
}

@pragma('vm:never-inline')
double slerpScalar() {
  final qa = kQa, qb = kQb, qt = kQt, qo = kQo;
  for (var i = 0; i < kQN; i++) {
    final j = i * 4;
    final ax = qa[j], ay = qa[j + 1], az = qa[j + 2], aw = qa[j + 3];
    var bx = qb[j], by = qb[j + 1], bz = qb[j + 2], bw = qb[j + 3];
    final t = qt[i];
    var d = ax * bx + ay * by + az * bz + aw * bw;
    if (d < 0) {
      d = -d;
      bx = -bx;
      by = -by;
      bz = -bz;
      bw = -bw;
    }
    double wa, wb;
    if (d > 0.9995) {
      wa = 1 - t;
      wb = t;
    } else {
      final th = math.acos(d), s = math.sin(th);
      wa = math.sin((1 - t) * th) / s;
      wb = math.sin(t * th) / s;
    }
    final x = wa * ax + wb * bx, y = wa * ay + wb * by, z = wa * az + wb * bz, w = wa * aw + wb * bw;
    final inv = 1 / math.sqrt(x * x + y * y + z * z + w * w);
    qo[j] = x * inv;
    qo[j + 1] = y * inv;
    qo[j + 2] = z * inv;
    qo[j + 3] = w * inv;
  }
  return kQuatSum();
}
// 4. AABB vs frustum culling: 100k boxes (SoA centre + extent), 6 planes, 20 passes per run.
const kBN = 100000, kBPasses = 20;
final kBcx = Float32List(kBN), kBcy = Float32List(kBN), kBcz = Float32List(kBN);
final kBex = Float32List(kBN), kBey = Float32List(kBN), kBez = Float32List(kBN);
final kPlanes = Float32List(24), kBvis = Uint8List(kBN);
void kCullInit() {
  kS32 = 4;
  for (var i = 0; i < kBN; i++) {
    kBcx[i] = kRnd() * 200 - 100;
    kBcy[i] = kRnd() * 200 - 100;
    kBcz[i] = kRnd() * 200 - 100;
    kBex[i] = kRnd() * 2;
    kBey[i] = kRnd() * 2;
    kBez[i] = kRnd() * 2;
  }
  for (var p = 0; p < 6; p++) {
    final x = kRnd() - 0.5, y = kRnd() - 0.5, z = kRnd() - 0.5, l = math.sqrt(x * x + y * y + z * z);
    kPlanes[p * 4] = x / l;
    kPlanes[p * 4 + 1] = y / l;
    kPlanes[p * 4 + 2] = z / l;
    kPlanes[p * 4 + 3] = kRnd() * 60;
  }
}

@pragma('vm:never-inline')
double cullScalar() {
  final cxs = kBcx, cys = kBcy, czs = kBcz, exs = kBex, eys = kBey, ezs = kBez, pl = kPlanes, vis = kBvis;
  var count = 0;
  for (var pass = 0; pass < kBPasses; pass++) {
    for (var i = 0; i < kBN; i++) {
      final cx = cxs[i], cy = cys[i], cz = czs[i], ex = exs[i], ey = eys[i], ez = ezs[i];
      var visible = 1;
      for (var p = 0; p < 24; p += 4) {
        final dist = pl[p] * cx + pl[p + 1] * cy + pl[p + 2] * cz + pl[p + 3];
        final rad = pl[p].abs() * ex + pl[p + 1].abs() * ey + pl[p + 2].abs() * ez;
        if (dist + rad < 0) visible = 0;
      }
      vis[i] = visible;
      count += visible;
    }
  }
  return count.toDouble();
}

@pragma('vm:never-inline')
double cullSimd() {
  final cxs = Float32x4List.view(kBcx.buffer), cys = Float32x4List.view(kBcy.buffer);
  final czs = Float32x4List.view(kBcz.buffer), exs = Float32x4List.view(kBex.buffer);
  final eys = Float32x4List.view(kBey.buffer), ezs = Float32x4List.view(kBez.buffer);
  final pl = kPlanes, vis = kBvis, zero = Float32x4.zero();
  // Planes as splats: n, |n| and d per plane.
  final nx = [for (var p = 0; p < 6; p++) Float32x4.splat(pl[p * 4])];
  final ny = [for (var p = 0; p < 6; p++) Float32x4.splat(pl[p * 4 + 1])];
  final nz = [for (var p = 0; p < 6; p++) Float32x4.splat(pl[p * 4 + 2])];
  final nd = [for (var p = 0; p < 6; p++) Float32x4.splat(pl[p * 4 + 3])];
  final ax = [for (var p = 0; p < 6; p++) nx[p].abs()];
  final ay = [for (var p = 0; p < 6; p++) ny[p].abs()];
  final az = [for (var p = 0; p < 6; p++) nz[p].abs()];
  var count = 0;
  for (var pass = 0; pass < kBPasses; pass++) {
    for (var i = 0; i < kBN ~/ 4; i++) {
      final cx = cxs[i], cy = cys[i], cz = czs[i], ex = exs[i], ey = eys[i], ez = ezs[i];
      var m = Int32x4(-1, -1, -1, -1);
      for (var p = 0; p < 6; p++) {
        final s = nx[p] * cx + ny[p] * cy + nz[p] * cz + nd[p] + ax[p] * ex + ay[p] * ey + az[p] * ez;
        m = m & s.greaterThanOrEqual(zero);
      }
      final b = i * 4;
      final v0 = m.flagX ? 1 : 0, v1 = m.flagY ? 1 : 0, v2 = m.flagZ ? 1 : 0, v3 = m.flagW ? 1 : 0;
      vis[b] = v0;
      vis[b + 1] = v1;
      vis[b + 2] = v2;
      vis[b + 3] = v3;
      count += v0 + v1 + v2 + v3;
    }
  }
  return count.toDouble();
}

// 5. Linear-blend skinning: 50k vertices x 4 bones, 64 column-major 4x4 bone matrices, 10 passes per run.
const kVN = 50000, kVPasses = 10;
final kSpos = Float32List(kVN * 4), kSwt = Float32List(kVN * 4), kSout = Float32List(kVN * 4);
final kSidx = Uint8List(kVN * 4), kSbones = Float32List(64 * 16);
void kSkinInit() {
  kS32 = 5;
  for (var i = 0; i < 64 * 16; i++) {
    kSbones[i] = kRnd();
  }
  for (var i = 0; i < kVN; i++) {
    kSpos[i * 4] = kRnd();
    kSpos[i * 4 + 1] = kRnd();
    kSpos[i * 4 + 2] = kRnd();
    kSpos[i * 4 + 3] = 1;
    // C computes the weights in float; round each step the same way.
    final w0 = kF32(kRnd()), w1 = kF32(kRnd()), w2 = kF32(kRnd()), w3 = kF32(kRnd());
    final l = kF32(kF32(kF32(w0 + w1) + w2) + w3);
    kSwt[i * 4] = w0 / l;
    kSwt[i * 4 + 1] = w1 / l;
    kSwt[i * 4 + 2] = w2 / l;
    kSwt[i * 4 + 3] = w3 / l;
    for (var k = 0; k < 4; k++) {
      kSidx[i * 4 + k] = (kRnd() * 64).toInt();
    }
  }
}

final kF32box = Float32List(1);
double kF32(double v) => (kF32box..[0] = v)[0];

double kSkinSum() {
  var s = 0.0;
  for (var i = 0; i < kVN; i += 101) {
    s += kSout[i * 4] + kSout[i * 4 + 2];
  }
  return s;
}

@pragma('vm:never-inline')
double skinScalar() {
  final pos = kSpos, wt = kSwt, idx = kSidx, bones = kSbones, out = kSout;
  for (var pass = 0; pass < kVPasses; pass++) {
    for (var i = 0; i < kVN; i++) {
      final j = i * 4;
      final x = pos[j], y = pos[j + 1], z = pos[j + 2];
      var ox = 0.0, oy = 0.0, oz = 0.0, ow = 0.0;
      for (var k = 0; k < 4; k++) {
        final m = idx[j + k] * 16;
        final w = wt[j + k];
        ox += w * (bones[m] * x + bones[m + 4] * y + bones[m + 8] * z + bones[m + 12]);
        oy += w * (bones[m + 1] * x + bones[m + 5] * y + bones[m + 9] * z + bones[m + 13]);
        oz += w * (bones[m + 2] * x + bones[m + 6] * y + bones[m + 10] * z + bones[m + 14]);
        ow += w * (bones[m + 3] * x + bones[m + 7] * y + bones[m + 11] * z + bones[m + 15]);
      }
      out[j] = ox;
      out[j + 1] = oy;
      out[j + 2] = oz;
      out[j + 3] = ow;
    }
  }
  return kSkinSum();
}

@pragma('vm:never-inline')
double skinSimd() {
  final pos = Float32x4List.view(kSpos.buffer), wt = Float32x4List.view(kSwt.buffer);
  final bones = Float32x4List.view(kSbones.buffer), out = Float32x4List.view(kSout.buffer);
  final idx = kSidx;
  for (var pass = 0; pass < kVPasses; pass++) {
    for (var i = 0; i < kVN; i++) {
      final p = pos[i], w = wt[i];
      final x = p.shuffle(Float32x4.xxxx), y = p.shuffle(Float32x4.yyyy), z = p.shuffle(Float32x4.zzzz);
      final j = i * 4;
      var m = idx[j] * 4;
      var acc = (bones[m] * x + bones[m + 1] * y + bones[m + 2] * z + bones[m + 3]) * w.shuffle(Float32x4.xxxx);
      m = idx[j + 1] * 4;
      acc += (bones[m] * x + bones[m + 1] * y + bones[m + 2] * z + bones[m + 3]) * w.shuffle(Float32x4.yyyy);
      m = idx[j + 2] * 4;
      acc += (bones[m] * x + bones[m + 1] * y + bones[m + 2] * z + bones[m + 3]) * w.shuffle(Float32x4.zzzz);
      m = idx[j + 3] * 4;
      acc += (bones[m] * x + bones[m + 1] * y + bones[m + 2] * z + bones[m + 3]) * w.shuffle(Float32x4.wwww);
      out[i] = acc;
    }
  }
  return kSkinSum();
}

// 6. Hash map: open addressing, linear probing, 2^21 slots; 1M inserts then 1M lookups (half of them misses).
const kHN = 1 << 20, kHCap = 1 << 21;
final kHkeys = Int64List(kHCap), kHvals = Int64List(kHCap);

@pragma('vm:never-inline')
double hashOpen() {
  final keys = kHkeys, vals = kHvals;
  keys.fillRange(0, kHCap, 0);
  kS64 = 7;
  for (var i = 0; i < kHN; i++) {
    final k = kRnd64() | 1;
    var h = (k * 0x9E3779B97F4A7C15) >>> 43;
    while (keys[h] != 0 && keys[h] != k) {
      h = (h + 1) & (kHCap - 1);
    }
    keys[h] = k;
    vals[h] = i;
  }
  kS64 = 7;
  var sum = 0;
  for (var i = 0; i < kHN; i++) {
    var k = kRnd64() | 1;
    if (i & 1 != 0) k ^= 2;
    var h = (k * 0x9E3779B97F4A7C15) >>> 43;
    while (keys[h] != 0) {
      if (keys[h] == k) {
        sum += vals[h];
        break;
      }
      h = (h + 1) & (kHCap - 1);
    }
  }
  return sum.toDouble();
}

@pragma('vm:never-inline')
double hashMap() {
  final map = <int, int>{};
  kS64 = 7;
  for (var i = 0; i < kHN; i++) {
    map[kRnd64() | 1] = i;
  }
  kS64 = 7;
  var sum = 0;
  for (var i = 0; i < kHN; i++) {
    var k = kRnd64() | 1;
    if (i & 1 != 0) k ^= 2;
    final v = map[k];
    if (v != null) sum += v;
  }
  return sum.toDouble();
}


// Changed by the patch: proves which version runs.
@pragma('vm:never-inline')
String version() => 'release';

// Call-heavy kernels (SP-014 measurements): where the cost is calls, not arithmetic. `calls/static` measures the
// patchable-call sequence on hot app calls (AOT vs AOT with --splorbird-patchable-calls); interpreted, the cost of
// bytecode calling bytecode and of bytecode calling AOT.
const kCallN = 200000;

@pragma('vm:never-inline')
int callLeaf(int a, int b) => (a ^ b) + 1;

@pragma('vm:never-inline')
int callMid(int a) => callLeaf(a, a >> 1) + callLeaf(a >> 2, 3);

double callsStatic() {
  var s = 0;
  for (var i = 0; i < kCallN; i++) {
    s = (s + callMid(i)) & 0xffffff;
  }
  return s.toDouble();
}

abstract class CallShape {
  @pragma('vm:never-inline')
  int area(int k);
}

class CallSq extends CallShape {
  final int s;
  CallSq(this.s);
  @override
  @pragma('vm:never-inline')
  int area(int k) => s * s + k;
}

class CallRect extends CallShape {
  final int w, h;
  CallRect(this.w, this.h);
  @override
  @pragma('vm:never-inline')
  int area(int k) => w * h - k;
}

final kCallShapes = <CallShape>[CallSq(3), CallRect(2, 5), CallSq(4), CallRect(1, 7)];

double callsVirtual() {
  var s = 0;
  final shapes = kCallShapes;
  for (var i = 0; i < kCallN; i++) {
    s = (s + shapes[i & 3].area(i)) & 0xffffff;
  }
  return s.toDouble();
}

double callsClosure() {
  var s = 0;
  int f(int x) => x * 3 + 1;
  final g = f;
  for (var i = 0; i < kCallN; i++) {
    s = (s + g(i)) & 0xffffff;
  }
  return s.toDouble();
}
