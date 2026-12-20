# ZYGOTE EQ research - numerical verification of filter formulas (numpy only)
import numpy as np, math, time, sys
np.set_printoptions(precision=4, suppress=True)
PI = np.pi

def db(x):
    return 20*np.log10(np.maximum(np.abs(x), 1e-300))

def H_ba(b, a, w):
    z1 = np.exp(-1j*w)
    return (b[0] + b[1]*z1 + b[2]*z1*z1)/(a[0] + a[1]*z1 + a[2]*z1*z1)

# ---------------- designs ----------------
def rbj(kind, f0, Q, gdb, fs):
    A = 10**(gdb/40); w0 = 2*PI*f0/fs; c = math.cos(w0); s = math.sin(w0); al = s/(2*Q)
    if kind == 'peak':
        b = [1+al*A, -2*c, 1-al*A]; a = [1+al/A, -2*c, 1-al/A]
    elif kind == 'lowshelf':
        sq = 2*math.sqrt(A)*al
        b = [A*((A+1)-(A-1)*c+sq), 2*A*((A-1)-(A+1)*c), A*((A+1)-(A-1)*c-sq)]
        a = [(A+1)+(A-1)*c+sq, -2*((A-1)+(A+1)*c), (A+1)+(A-1)*c-sq]
    elif kind == 'highshelf':
        sq = 2*math.sqrt(A)*al
        b = [A*((A+1)+(A-1)*c+sq), -2*A*((A-1)+(A+1)*c), A*((A+1)+(A-1)*c-sq)]
        a = [(A+1)-(A-1)*c+sq, 2*((A-1)-(A+1)*c), (A+1)-(A-1)*c-sq]
    elif kind == 'lp':
        b = [(1-c)/2, 1-c, (1-c)/2]; a = [1+al, -2*c, 1-al]
    elif kind == 'hp':
        b = [(1+c)/2, -(1+c), (1+c)/2]; a = [1+al, -2*c, 1-al]
    elif kind == 'notch':
        b = [1, -2*c, 1]; a = [1+al, -2*c, 1-al]
    b = np.array(b, float); a = np.array(a, float)
    return b/a[0], a/a[0]

def analog(kind, f, f0, Q, gdb):
    A = 10**(gdb/40); s = 1j*np.asarray(f, float)/f0
    if kind == 'peak':
        return (s*s + s*(A/Q) + 1)/(s*s + s/(A*Q) + 1)
    if kind == 'lowshelf':
        return A*(s*s + (math.sqrt(A)/Q)*s + A)/(A*s*s + (math.sqrt(A)/Q)*s + 1)
    if kind == 'highshelf':
        return A*(A*s*s + (math.sqrt(A)/Q)*s + 1)/(s*s + (math.sqrt(A)/Q)*s + A)
    if kind == 'lp':
        return 1/(s*s + s/Q + 1)
    if kind == 'hp':
        return s*s/(s*s + s/Q + 1)

def ii_poles(w0, q):
    if q <= 1:
        a1 = -2*math.exp(-q*w0)*math.cos(math.sqrt(1-q*q)*w0)
    else:
        a1 = -2*math.exp(-q*w0)*math.cosh(math.sqrt(q*q-1)*w0)
    a2 = math.exp(-2*q*w0)
    return a1, a2

def vic_phis(w):
    p1 = math.sin(w/2)**2; p0 = 1-p1; return p0, p1, 4*p0*p1

def vicanek_peak(f0, Q, gdb, fs):
    G = 10**(gdb/20); w0 = 2*PI*f0/fs
    a1, a2 = ii_poles(w0, 1/(2*Q*math.sqrt(G)))
    p0, p1, p2 = vic_phis(w0)
    A0 = (1+a1+a2)**2; A1 = (1-a1+a2)**2; A2 = -4*a2
    R1 = (A0*p0 + A1*p1 + A2*p2)*G*G
    R2 = (-A0 + A1 + 4*(p0-p1)*A2)*G*G
    B0 = A0
    B2 = (R1 - R2*p1 - B0)/(4*p1*p1)
    B1 = R2 + B0 + 4*(p1-p0)*B2
    W = 0.5*(math.sqrt(B0) + math.sqrt(B1))
    b0 = 0.5*(W + math.sqrt(W*W + B2)); b1 = 0.5*(math.sqrt(B0) - math.sqrt(B1)); b2 = -B2/(4*b0)
    return np.array([b0, b1, b2]), np.array([1.0, a1, a2])

def vicanek_lp(f0, Q, fs):
    w0 = 2*PI*f0/fs; a1, a2 = ii_poles(w0, 1/(2*Q)); p0, p1, p2 = vic_phis(w0)
    A0 = (1+a1+a2)**2; A1 = (1-a1+a2)**2; A2 = -4*a2
    B0 = A0; R1 = (A0*p0 + A1*p1 + A2*p2)*Q*Q; B1 = (R1 - B0*p0)/p1
    b0 = 0.5*(math.sqrt(B0) + math.sqrt(B1)); b1 = math.sqrt(B0) - b0
    return np.array([b0, b1, 0.0]), np.array([1.0, a1, a2])

def vicanek_lp_simple(f0, Q, fs):
    w0 = 2*PI*f0/fs; a1, a2 = ii_poles(w0, 1/(2*Q)); f = w0/PI
    r0 = 1+a1+a2; r1 = (1-a1+a2)*f*f/math.sqrt((1-f*f)**2 + f*f/(Q*Q))
    b0 = (r0+r1)/2; b1 = r0-b0
    return np.array([b0, b1, 0.0]), np.array([1.0, a1, a2])

def vicanek_hp(f0, Q, fs):
    w0 = 2*PI*f0/fs; a1, a2 = ii_poles(w0, 1/(2*Q)); p0, p1, p2 = vic_phis(w0)
    A0 = (1+a1+a2)**2; A1 = (1-a1+a2)**2; A2 = -4*a2
    b0 = Q*math.sqrt(A0*p0 + A1*p1 + A2*p2)/(4*p1)
    return np.array([b0, -2*b0, b0]), np.array([1.0, a1, a2])

def orfanidis_peak(f0, Q, gdb, fs):
    G0 = 1.0; G = 10**(gdb/20); GB = math.sqrt(G); w0 = 2*PI*f0/fs; Dw = w0/Q
    F = abs(G**2 - GB**2); G00 = abs(G**2 - G0**2); F00 = abs(GB**2 - G0**2)
    num = G0**2*(w0**2 - PI**2)**2 + G**2*F00*PI**2*Dw**2/F
    den = (w0**2 - PI**2)**2 + F00*PI**2*Dw**2/F
    G1 = math.sqrt(num/den)
    G01 = abs(G**2 - G0*G1); G11 = abs(G**2 - G1**2); F01 = abs(GB**2 - G0*G1); F11 = abs(GB**2 - G1**2)
    W2 = math.sqrt(G11/G00)*math.tan(w0/2)**2
    DW = (1 + math.sqrt(F00/F11)*W2)*math.tan(Dw/2)
    C = F11*DW**2 - 2*W2*(F01 - math.sqrt(F00*F11))
    D = 2*W2*(G01 - math.sqrt(G00*G11))
    A = math.sqrt((C+D)/F); B = math.sqrt((G**2*C + GB**2*D)/F)
    b = np.array([G1 + G0*W2 + B, -2*(G1 - G0*W2), G1 - B + G0*W2])/(1+W2+A)
    a = np.array([1.0, -2*(1-W2)/(1+W2+A), (1+W2-A)/(1+W2+A)])
    return b, a, G1

def svf_coeffs(kind, f0, Q, gdb, fs):
    A = 10**(gdb/40); t = math.tan(PI*f0/fs)
    if kind == 'peak':
        g = t; k = 1/(Q*A); m = (1.0, k*(A*A-1), 0.0)
    elif kind == 'lowshelf':
        g = t/math.sqrt(A); k = 1/Q; m = (1.0, k*(A-1), A*A-1)
    elif kind == 'highshelf':
        g = t*math.sqrt(A); k = 1/Q; m = (A*A, k*(1-A)*A, 1-A*A)
    elif kind == 'hp':
        g = t; k = 1/Q; m = (1.0, -k, -1.0)
    elif kind == 'lp':
        g = t; k = 1/Q; m = (0.0, 0.0, 1.0)
    a1 = 1/(1 + g*(g+k)); a2 = g*a1; a3 = g*a2
    return (a1, a2, a3) + m, g, k

# ---------------- runners ----------------
def run_df1(x, b, a, T):
    b0, b1, b2 = [T(v) for v in b]; a1, a2 = T(a[1]), T(a[2])
    x1 = x2 = y1 = y2 = T(0); y = np.empty(len(x), dtype=np.float64)
    for n, xn in enumerate(x):
        yn = b0*xn + b1*x1 + b2*x2 - a1*y1 - a2*y2
        x2 = x1; x1 = xn; y2 = y1; y1 = yn; y[n] = yn
    return y

def run_df2(x, b, a, T):
    b0, b1, b2 = [T(v) for v in b]; a1, a2 = T(a[1]), T(a[2])
    w1 = w2 = T(0); y = np.empty(len(x))
    for n, xn in enumerate(x):
        w = xn - a1*w1 - a2*w2
        y[n] = b0*w + b1*w1 + b2*w2
        w2 = w1; w1 = w
    return y

def run_tdf2(x, b, a, T):
    b0, b1, b2 = [T(v) for v in b]; a1, a2 = T(a[1]), T(a[2])
    s1 = s2 = T(0); y = np.empty(len(x))
    for n, xn in enumerate(x):
        yn = b0*xn + s1
        s1 = b1*xn - a1*yn + s2
        s2 = b2*xn - a2*yn
        y[n] = yn
    return y

def run_svf(x, c, T):
    a1, a2, a3, m0, m1, m2 = [T(v) for v in c]; two = T(2)
    ic1 = ic2 = T(0); y = np.empty(len(x))
    for n, v0 in enumerate(x):
        v3 = v0 - ic2
        v1 = a1*ic1 + a2*v3
        v2 = ic2 + a2*ic1 + a3*v3
        ic1 = two*v1 - ic1
        ic2 = two*v2 - ic2
        y[n] = m0*v0 + m1*v1 + m2*v2
    return y

def section(t):
    print('\n' + '='*8 + ' ' + t + ' ' + '='*8); sys.stdout.flush()

# ===== A. verify designs =====
section('A1. Simper SVF vs RBJ biquad (float64 impulse responses)')
imp = np.zeros(4096); imp[0] = 1.0
for kind, f0, Q, g in [('peak', 1000, 1.0, 12), ('peak', 50, 4.32, -12), ('lowshelf', 200, 0.707, 9), ('highshelf', 6000, 0.707, -6), ('hp', 30, 0.707, 0), ('lp', 15000, 0.707, 0)]:
    b, a = rbj(kind, f0, Q, g, 48000)
    c, _, _ = svf_coeffs(kind, f0, Q, g, 48000)
    yr = run_df1(imp, b, a, float); ys = run_svf(imp, c, float)
    print(f'{kind:9s} f0={f0:6} Q={Q:5} g={g:4}: max|h_svf-h_rbj| = {np.max(np.abs(yr-ys)):.2e}')

section('A2. Orfanidis / Vicanek design verification at fs=48k')
for f0, Q, g in [(1000, 1.0, 12), (10000, 1.0, 12), (16000, 2.0, -12), (19000, 3.0, 12)]:
    fs = 48000; w0 = 2*PI*f0/fs; G = 10**(g/20)
    try:
        b, a, G1 = orfanidis_peak(f0, Q, g, fs)
        Hd = lambda w: abs(H_ba(b, a, np.array([w]))[0])
        wg = np.linspace(1e-6, PI, 400001); Hm = np.abs(H_ba(b, a, wg))
        # band edges at GB=sqrt(G) around peak
        GB = math.sqrt(G); idx = np.where((Hm-GB)*np.sign(g) >= 0)[0]
        bw = (wg[idx[-1]] - wg[idx[0]]) if len(idx) else float('nan')
        print(f'Orfanidis f0={f0} Q={Q} g={g}: |H(0)|={Hd(1e-9):.6f} |H(pi)|={Hd(PI):.6f} (G1 target {G1:.6f}, analog {abs(analog("peak", fs/2, f0, Q, g)):.6f}) |H(w0)|dB={db(Hd(w0)):.4f} (target {g}) peak at {wg[np.argmax(Hm*np.sign(g) if g>0 else -Hm)]*fs/(2*PI):.1f} Hz; BW@GB = {bw:.5f} rad (target w0/Q={w0/Q:.5f})')
    except Exception as e:
        print(f'Orfanidis f0={f0} Q={Q} g={g}: FAILED ({e})')
    try:
        b, a = vicanek_peak(f0, Q, g, fs)
        Hm = np.abs(H_ba(b, a, wg)); ip = np.argmax(Hm) if g > 0 else np.argmin(Hm)
        r = np.abs(np.roots(a)); rz = np.abs(np.roots(b))
        print(f'Vicanek   f0={f0} Q={Q} g={g}: |H(0)|={abs(H_ba(b,a,np.array([1e-9]))[0]):.6f} |H(w0)|dB={db(abs(H_ba(b,a,np.array([w0]))[0])):.4f} extremum at {wg[ip]*fs/(2*PI):.1f} Hz; |H(pi)|dB={db(abs(H_ba(b,a,np.array([PI]))[0])):.3f} vs analog {db(abs(analog("peak", fs/2, f0, Q, g))):.3f}; pole radii {r}, zero radii {rz}')
    except Exception as e:
        print(f'Vicanek   f0={f0} Q={Q} g={g}: FAILED ({e})')
for f0, Q in [(1000, 0.707), (15000, 0.707), (15000, 3.0)]:
    fs = 48000; w0 = 2*PI*f0/fs
    b, a = vicanek_lp(f0, Q, fs); bh, ah = vicanek_hp(f0, Q, fs)
    print(f'Vicanek LP f0={f0} Q={Q}: |H(0)|={abs(H_ba(b,a,np.array([1e-9]))[0]):.6f}, |H(w0)|={abs(H_ba(b,a,np.array([w0]))[0]):.5f} (target Q={Q}); HP |H(w0)|={abs(H_ba(bh,ah,np.array([w0]))[0]):.5f}')

# ===== B. cramping table =====
section('B. Magnitude deviation from analog prototype (dB), 20 Hz .. min(20k, 0.9999*fs/2)')
def dev(b, a, kind, f0, Q, g, fs):
    fmax = min(20000.0, 0.9999*fs/2); f = np.geomspace(20, fmax, 4000)
    e = db(H_ba(b, a, 2*PI*f/fs)) - db(analog(kind, f, f0, Q, g))
    i = np.argmax(np.abs(e)); return e[i], f[i], e[-1]
print('kind  fs     f0     Q    gain | RBJ maxdev@f (dev@20k) | Orfanidis maxdev | Vicanek maxdev')
for fs in [44100, 48000, 96000]:
    for f0, Q, g in [(1000, 1.0, 12), (5000, 1.0, 12), (10000, 1.0, 12), (10000, 0.5, 12), (15000, 1.0, 12), (15000, 2.0, 12), (18000, 2.0, -12)]:
        b, a = rbj('peak', f0, Q, g, fs); r = dev(b, a, 'peak', f0, Q, g, fs)
        try:
            bo, ao, _ = orfanidis_peak(f0, Q, g, fs); o = dev(bo, ao, 'peak', f0, Q, g, fs); os_ = f'{o[0]:+7.2f}@{o[1]:6.0f} ({o[2]:+6.2f})'
        except Exception as e:
            os_ = '   n/a (spec infeasible)   '
        try:
            bv, av = vicanek_peak(f0, Q, g, fs); v = dev(bv, av, 'peak', f0, Q, g, fs); vs = f'{v[0]:+7.2f}@{v[1]:6.0f} ({v[2]:+6.2f})'
        except Exception as e:
            vs = f'n/a ({e})'
        print(f'peak {fs:6} {f0:6} {Q:4} {g:+4} | {r[0]:+7.2f}@{r[1]:6.0f} ({r[2]:+6.2f}) | {os_} | {vs}')
for fs in [44100, 48000]:
    for f0, Q in [(10000, 0.707), (15000, 0.707), (18000, 0.707)]:
        b, a = rbj('lp', f0, Q, 0, fs); r = dev(b, a, 'lp', f0, Q, 0, fs)
        bv, av = vicanek_lp(f0, Q, fs); v = dev(bv, av, 'lp', f0, Q, 0, fs)
        bs, as_ = vicanek_lp_simple(f0, Q, fs); s = dev(bs, as_, 'lp', f0, Q, 0, fs)
        print(f'lp   {fs:6} {f0:6} {Q:5} | RBJ {r[0]:+7.2f}@{r[1]:6.0f} ({r[2]:+6.2f}) | VicMatched {v[0]:+7.2f}@{v[1]:6.0f} | VicSimple {s[0]:+7.2f}@{s[1]:6.0f}')
    for f0, Q, g in [(8000, 0.707, 6), (12000, 0.707, 6)]:
        b, a = rbj('highshelf', f0, Q, g, fs); r = dev(b, a, 'highshelf', f0, Q, g, fs)
        print(f'hshelf {fs:6} {f0:6} {Q:5} {g:+3} | RBJ maxdev {r[0]:+7.2f}@{r[1]:6.0f} (dev@20k {r[2]:+6.2f})')

# ===== C. float32 precision of structures =====
section('C. float32 structures vs float64 reference: SNR (dB) of output error, white noise input')
rng = np.random.default_rng(1); N = 32768
x64 = (rng.random(N)*2-1)*0.5; x32 = x64.astype(np.float32); xq = x32.astype(np.float64)
cases = [('peak', 30, 4.32, 12), ('peak', 1000, 1.0, 12), ('hp', 20, 0.707, 0), ('lowshelf', 40, 0.707, 9)]
for fs in [48000, 192000]:
    for kind, f0, Q, g in cases:
        b, a = rbj(kind, f0, Q, g, fs); c, gg, kk = svf_coeffs(kind, f0, Q, g, fs)
        ref = run_df1(xq, b, a, float)
        out = {}
        out['DF1'] = run_df1(x32, b, a, np.float32)
        out['DF2'] = run_df2(x32, b, a, np.float32)
        out['TDF2'] = run_tdf2(x32, b, a, np.float32)
        out['SVF'] = run_svf(x32, c, np.float32)
        out['SVF64'] = run_svf(xq, c, float)
        out['TDF2_64'] = run_tdf2(xq, b, a, float)
        P = np.sum(ref**2)
        s = '  '.join(f'{k}:{10*np.log10(P/max(np.sum((v-ref)**2),1e-300)):6.1f}' for k, v in out.items())
        # coefficient-only quantization effect (direct form) at f0
        b32 = b.astype(np.float32).astype(float); a32 = a.astype(np.float32).astype(float)
        w0 = 2*PI*f0/fs
        dq = db(H_ba(b32, a32, np.array([w0]))[0]) - db(H_ba(b, a, np.array([w0]))[0])
        r64 = np.max(np.abs(np.roots(a))); r32 = np.max(np.abs(np.roots(a32)))
        print(f'fs={fs:6} {kind:8s} f0={f0:5} Q={Q:5} g={g:+3}: {s} | DF coef-only f32 err at f0: {dq:+.4f} dB; pole radius 1-r: f64 {1-r64:.3e} f32 {1-r32:.3e}')
        sys.stdout.flush()

# ===== D. Butterworth Q per section =====
section('D. Butterworth section Qs (analog prototype)')
for Nn in range(1, 9):
    qs = []
    if Nn % 2 == 0:
        for k in range(1, Nn//2+1):
            qs.append(1/(2*math.cos((2*k-1)*PI/(2*Nn))))
        extra = ''
    else:
        for k in range(1, (Nn-1)//2+1):
            qs.append(1/(2*math.cos(k*PI/Nn)))
        extra = ' + 1st-order section'
    print(f'order {Nn} ({6*Nn} dB/oct): Q = {[round(q,4) for q in sorted(qs)]}{extra}')

# ===== E. time-varying stability (state matrices) =====
section('E. Period-2 coefficient switching: spectral radius of A2*A1 (direct form vs TPT SVF), fs=48k')
def A_df(f0, Q, fs):
    b, a = rbj('lp', f0, Q, 0, fs); return np.array([[-a[1], -a[2]], [1.0, 0.0]])
def A_svf(f0, Q, fs):
    g = math.tan(PI*f0/fs); k = 1/Q; a1 = 1/(1+g*(g+k)); a2 = g*a1; a3 = g*a2
    return np.array([[2*a1-1, -2*a2], [2*a2, 1-2*a3]])
rng = np.random.default_rng(7); worst_df = (0, None); worst_svf = (0, None); maxnorm = 0
for t in range(20000):
    f1, f2 = np.exp(rng.uniform(np.log(20), np.log(20000), 2)); q1, q2 = np.exp(rng.uniform(np.log(0.5), np.log(30), 2))
    M = A_df(f2, q2, 48000) @ A_df(f1, q1, 48000); rho = max(abs(np.linalg.eigvals(M)))
    if rho > worst_df[0]: worst_df = (rho, (f1, q1, f2, q2))
    S1 = A_svf(f1, q1, 48000); S2 = A_svf(f2, q2, 48000); rho = max(abs(np.linalg.eigvals(S2 @ S1)))
    if rho > worst_svf[0]: worst_svf = (rho, (f1, q1, f2, q2))
    maxnorm = max(maxnorm, np.linalg.norm(S1, 2))
print(f'direct form worst rho(A2A1) = {worst_df[0]:.4f} for (f1,Q1,f2,Q2)={tuple(round(v,2) for v in worst_df[1])}')
print(f'TPT SVF     worst rho(A2A1) = {worst_svf[0]:.6f} for {tuple(round(v,2) for v in worst_svf[1])}')
print(f'TPT SVF max spectral norm ||A|| over samples = {maxnorm:.6f}')
# demo: alternate two stable filters each sample, start from unit state
f1, q1, f2, q2 = worst_df[1]
v = np.array([1.0, 0.0]); u = np.array([1.0, 0.0])
for n in range(2000):
    v = (A_df(f1, q1, 48000) if n % 2 == 0 else A_df(f2, q2, 48000)) @ v
    u = (A_svf(f1, q1, 48000) if n % 2 == 0 else A_svf(f2, q2, 48000)) @ u
print(f'after 2000 alternating steps: |state| direct form = {np.linalg.norm(v):.3e}, SVF = {np.linalg.norm(u):.3e}')
print('done part 1'); sys.stdout.flush()
