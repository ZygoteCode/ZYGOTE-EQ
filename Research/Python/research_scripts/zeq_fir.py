# ZYGOTE EQ research - linear-phase FIR accuracy, pre-ringing, cepstral min/mixed phase (numpy only)
import numpy as np, math, sys
PI = np.pi
def db(x): return 20*np.log10(np.maximum(np.abs(x), 1e-300))

def analog(kind, f, f0, Q, gdb):
    A = 10**(gdb/40); s = 1j*np.asarray(f, float)/f0
    if kind == 'peak': return (s*s + s*(A/Q) + 1)/(s*s + s/(A*Q) + 1)
    if kind == 'lowshelf': return A*(s*s + (math.sqrt(A)/Q)*s + A)/(A*s*s + (math.sqrt(A)/Q)*s + 1)
    if kind == 'hp': return s*s/(s*s + s/Q + 1)

def rbj_peak(f0, Q, gdb, fs):
    A = 10**(gdb/40); w0 = 2*PI*f0/fs; c = math.cos(w0); al = math.sin(w0)/(2*Q)
    b = np.array([1+al*A, -2*c, 1-al*A]); a = np.array([1+al/A, -2*c, 1-al/A]); return b/a[0], a/a[0]

def H_ba(b, a, w):
    z1 = np.exp(-1j*w); return (b[0]+b[1]*z1+b[2]*z1*z1)/(a[0]+a[1]*z1+a[2]*z1*z1)

def section(t): print('\n' + '='*8 + ' ' + t + ' ' + '='*8); sys.stdout.flush()

fs = 48000; M = 2**21
fgrid = np.arange(M//2+1)*fs/M
band = (fgrid >= 20) & (fgrid <= 20000)

section('F. Linear-phase FIR (window method on analog target), max |dB error| 20 Hz-20 kHz, fs=48k')
cases = [('peak', 25, 4.32, 12), ('peak', 25, 4.32, -12), ('peak', 31.5, 4.32, 12), ('peak', 63, 1.41, 12), ('peak', 100, 4.32, 12), ('peak', 1000, 4.32, 12), ('lowshelf', 60, 0.707, 6), ('hp', 20, 0.707, 0)]
Ls = [512, 1024, 2048, 4096, 8192, 16384, 32768]
print('case                      window  ' + '  '.join(f'L={L:5d}' for L in Ls))
print('latency L (ms @48k)               ' + '  '.join(f'{1000*L/fs:7.1f}' for L in Ls))
for kind, f0, Q, g in cases:
    T = np.abs(analog(kind, fgrid, f0, Q, g)); T[0] = max(T[0], 1e-12)
    h0 = np.fft.irfft(T, n=M)  # zero-phase ideal, circular around n=0
    for wname in ['rect', 'hann', 'kaiser8']:
        errs = []
        for L in Ls:
            n = np.arange(-L, L+1)
            if wname == 'rect': w = np.ones(2*L+1)
            elif wname == 'hann': w = 0.5 + 0.5*np.cos(PI*n/(L+1))
            else: w = np.kaiser(2*L+1, 8.0)
            buf = np.zeros(M); buf[n % M] = h0[n % M]*w
            Hf = np.fft.rfft(buf).real
            e = np.max(np.abs(db(Hf[band]) - db(T[band])))
            errs.append(e)
        print(f'{kind:8s} f0={f0:6} Q={Q:4} g={g:+3}  {wname:7s} ' + '  '.join(f'{e:7.2f}' for e in errs))
    sys.stdout.flush()

section('G. Pre-ringing of ideal linear-phase (zero-phase) bells, fs=48k: span before main peak where |h| > peak-X dB')
for f0, Q, g in [(50, 1.0, 12), (50, 4.32, 12), (100, 4.32, 12), (100, 4.32, -12), (1000, 4.32, 12), (1000, 1.0, 12), (5000, 4.32, 12)]:
    T = np.abs(analog('peak', fgrid, f0, Q, g)); h0 = np.fft.irfft(T, n=M)
    pk = abs(h0[0]); hpos = np.abs(h0[1:M//2])
    spans = []
    for X in [40, 60, 80]:
        idx = np.where(hpos > pk*10**(-X/20))[0]
        spans.append(1000*(idx[-1]+1)/fs if len(idx) else 0.0)
    Epre = np.sum(h0[M//2+1:]**2)/np.sum(h0**2)
    print(f'peak f0={f0:5} Q={Q:4} g={g:+3}: pre-ring span >-40dB {spans[0]:7.2f} ms, >-60dB {spans[1]:7.2f} ms, >-80dB {spans[2]:7.2f} ms; pre-energy fraction {10*np.log10(Epre):6.1f} dB')

section('H. Fractional-phase (cepstral) family: alpha=0 linear(zero)-phase .. 1 minimum-phase, analog bell target, fs=48k')
nidx = np.fft.fftfreq(M, d=1.0/M).astype(np.int64)  # signed sample index
for f0, Q, g in [(100, 4.32, 12), (1000, 1.0, 12), (60, 2.0, -12)]:
    Tf = np.abs(analog('peak', np.abs(np.fft.fftfreq(M, d=1.0/fs)), f0, Q, g))
    c = np.fft.ifft(np.log(Tf)).real
    for alpha in [0.0, 0.25, 0.5, 0.75, 1.0]:
        ca = c.copy(); ca[1:M//2] *= (1+alpha); ca[M//2+1:] *= (1-alpha)
        Hc = np.exp(np.fft.fft(ca)); h = np.fft.ifft(Hc).real
        ip = np.argmax(np.abs(h)); npk = nidx[ip]
        pre = nidx < npk
        Epre = np.sum(h[pre]**2)/np.sum(h**2)
        thr = np.abs(h[ip])*10**(-60/20)
        cand = np.where(pre & (np.abs(h) > thr))[0]
        span = 1000*(npk - nidx[cand].min())/fs if len(cand) else 0.0
        # group delay via ramp method, relative to the peak position
        Hh = np.fft.fft(h); Hr = np.fft.fft(nidx*h)
        tau = np.real(Hr/Hh)  # samples
        fpos = np.fft.fftfreq(M, d=1.0/fs); sel = (fpos >= 20) & (fpos <= 20000)
        gd = tau[sel]; dev = (gd.max() - gd.min())*1000/fs
        magerr = np.max(np.abs(db(Hh[sel]) - db(Tf[sel])))
        print(f'peak f0={f0:5} Q={Q:4} g={g:+3} alpha={alpha:4.2f}: peak at n={npk:4d}, pre-energy {10*np.log10(max(Epre,1e-30)):7.1f} dB, pre-ring >-60dB {span:7.2f} ms, group-delay spread 20-20k {dev:7.3f} ms, mag err {magerr:.1e} dB')
    sys.stdout.flush()

section('I. Minimum phase from magnitude via real cepstrum: error vs FFT size (RBJ bell 30 Hz Q4.32 +12 dB, fs=48k, true min-phase = the IIR)')
b, a = rbj_peak(30, 4.32, 12, fs)
# reference IIR impulse response (long)
Lr = 2**21; himp = np.zeros(Lr); x1 = x2 = y1 = y2 = 0.0
for n in range(Lr if False else 300000):
    xn = 1.0 if n == 0 else 0.0
    yn = b[0]*xn + b[1]*x1 + b[2]*x2 - a[1]*y1 - a[2]*y2
    x2 = x1; x1 = xn; y2 = y1; y1 = yn; himp[n] = yn
r = max(abs(np.roots(a))); print(f'pole radius r = {r:.8f}, 1/(1-r) = {1/(1-r):.0f} samples; IIR |h| falls below 1e-6*max after n = {np.where(np.abs(himp) > 1e-6*np.max(np.abs(himp)))[0][-1]} samples')
for Mc in [4096, 8192, 16384, 65536, 262144, 1048576]:
    wk = 2*PI*np.arange(Mc)/Mc; Hk = H_ba(b, a, wk)
    c = np.fft.ifft(np.log(np.abs(Hk))).real
    cm = np.zeros(Mc); cm[0] = c[0]; cm[1:Mc//2] = 2*c[1:Mc//2]; cm[Mc//2] = c[Mc//2]
    Hm = np.exp(np.fft.fft(cm)); hm = np.fft.ifft(Hm).real
    fk = np.arange(Mc)*fs/Mc; sel = (fk >= 20) & (fk <= 20000)
    ph = np.degrees(np.max(np.abs(np.angle(Hm[sel]/Hk[sel]))))
    ir = np.max(np.abs(hm - himp[:Mc]))/np.max(np.abs(himp))
    # magnitude between bins: evaluate length-Mc FIR on 8x denser grid
    Hd = np.fft.rfft(hm, n=8*Mc); fd = np.arange(len(Hd))*fs/(8*Mc); s2 = (fd >= 20) & (fd <= 20000)
    me = np.max(np.abs(db(Hd[s2]) - db(H_ba(b, a, 2*PI*fd[s2]/fs))))
    print(f'FFT size {Mc:8d}: max phase err {ph:8.4f} deg, max IR err {ir:.2e} (rel), magnitude err between bins {me:.3e} dB')

section('J. Uniformly partitioned overlap-save cost model (approximate flops/sample): 2 real FFTs of size 2B (~2.5*2B*log2(2B) each) + P=ceil(N/B) complex MACs on B+1 bins (8 flops)')
for Nf in [4097, 8193, 16385, 32769, 65537]:
    row = []
    for B in [32, 64, 128, 256, 512, 1024, 2048]:
        P = math.ceil(Nf/B); fft = 2.5*(2*B)*math.log2(2*B)
        row.append((2*fft + 8*P*(B+1))/B)
    print(f'N={Nf:6d}: ' + '  '.join(f'B={B}:{v:8.0f}' for B, v in zip([32,64,128,256,512,1024,2048], row)) + f' | direct-form {2*Nf} flops/sample')
print('done part 2')
