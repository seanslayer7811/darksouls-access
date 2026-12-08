// ---------- beacon sounds ----------
// DirectSound buffers holding tones made here (ported from RE5 Access). Each sound is played from a pool of
// duplicates, so pings can overlap; pan, volume and pitch are set per play.
struct Sound {
    IDirectSound8* ds = nullptr;
    IDirectSoundBuffer* ping = nullptr, * chime = nullptr, * goal = nullptr, * low = nullptr, * click = nullptr;
    IDirectSoundBuffer* block = nullptr, * dodge = nullptr;   // attack cues: can be blocked or parried / dodge
    IDirectSoundBuffer* pool[12]{}; int next = 0;
    IDirectSoundBuffer* Make(const std::vector<short>& pcm) {
        WAVEFORMATEX wf{ WAVE_FORMAT_PCM, 1, 44100, 88200, 2, 16, 0 };
        DSBUFFERDESC d{ sizeof d, DSBCAPS_CTRLPAN | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLFREQUENCY | DSBCAPS_GLOBALFOCUS, (DWORD)pcm.size() * 2, 0, &wf };
        IDirectSoundBuffer* b = nullptr;
        if (FAILED(ds->CreateSoundBuffer(&d, &b, nullptr))) return nullptr;
        void* p1; DWORD n1; void* p2; DWORD n2;
        if (SUCCEEDED(b->Lock(0, d.dwBufferBytes, &p1, &n1, &p2, &n2, 0))) { memcpy(p1, pcm.data(), n1); b->Unlock(p1, n1, p2, n2); }
        return b;
    }
    // A tone with a soft attack and an exponential fall; harmonics make it easier to place than a pure sine.
    static void Tone(std::vector<short>& out, float hz, float ms, float amp, float harm = 0.25f) {
        int n = (int)(44100 * ms / 1000);
        for (int i = 0; i < n; i++) {
            float t = i / 44100.f, env = fminf(1.f, i / 220.f) * expf(-t * 1000 / ms * 3);
            float s = sinf(6.2831853f * hz * t) + harm * sinf(6.2831853f * hz * 2 * t) + harm * 0.5f * sinf(6.2831853f * hz * 3 * t);
            out.push_back((short)(s / (1 + harm * 1.5f) * env * amp * 32767));
        }
    }
    static void Silence(std::vector<short>& out, float ms) { out.insert(out.end(), (size_t)(44100 * ms / 1000), 0); }
    bool Init(HWND w) {
        HMODULE m = LoadLibraryW(L"dsound.dll");
        auto create = m ? (HRESULT(WINAPI*)(LPCGUID, IDirectSound8**, LPUNKNOWN))GetProcAddress(m, "DirectSoundCreate8") : nullptr;
        if (!create || FAILED(create(nullptr, &ds, nullptr))) return false;
        ds->SetCooperativeLevel(w ? w : GetDesktopWindow(), DSSCL_PRIORITY);
        std::vector<short> a; Tone(a, 1046, 95, 0.6f); ping = Make(a);
        std::vector<short> b; Tone(b, 784, 70, 0.5f); Tone(b, 1175, 120, 0.5f); chime = Make(b);
        std::vector<short> c; Tone(c, 523, 110, 0.5f); Tone(c, 659, 110, 0.5f); Tone(c, 784, 110, 0.5f); Tone(c, 1046, 260, 0.5f); goal = Make(c);
        std::vector<short> e; Tone(e, 262, 170, 0.5f, 0.4f); low = Make(e);
        std::vector<short> k; Tone(k, 1568, 25, 0.35f, 0); click = Make(k);
        std::vector<short> hb; Tone(hb, 1976, 60, 0.6f, 0.1f); Tone(hb, 2349, 90, 0.6f, 0.1f); block = Make(hb);
        std::vector<short> lb; Tone(lb, 147, 260, 0.8f, 0.6f); dodge = Make(lb);
        return ping && chime && goal;
    }
    // pan -1 (left) .. 1 (right); volume 0..1; pitch factor.
    void Play(IDirectSoundBuffer* src, float pan, float vol, float pitch) {
        if (!ds || !src) return;
        IDirectSoundBuffer*& b = pool[next]; next = (next + 1) % 12;
        if (b) { b->Stop(); b->Release(); b = nullptr; }
        if (FAILED(ds->DuplicateSoundBuffer(src, &b)) || !b) return;
        b->SetPan((LONG)(fmaxf(-1, fminf(1, pan)) * 6000));
        b->SetVolume(vol <= 0.01f ? -6000 : (LONG)(2000 * log10f(vol)));
        b->SetFrequency((DWORD)(44100 * fmaxf(0.25f, fminf(3.f, pitch))));
        b->SetCurrentPosition(0); b->Play(0, 0, 0);
    }
};
