[English](README.md) | **Bahasa Indonesia**

# Unboundr — Ship of Harkinian: Unbound dengan ReDemake

Unboundr adalah build Android buatan RaynnCH dari
[port Unbound milik linkzenic](https://github.com/linkzenic/Unbound-Ports)
(basis: framework mod Unbound milik skijer di atas Ship of Harkinian dari
Harbour Masters), dengan set fitur **ReDemake** di atasnya: rasa Android native
untuk Ocarina of Time, bukan kontrol ala emulator.

- Package: `com.raynnch.unboundr` · Folder data: `/sdcard/Unboundr` · Mod: `/sdcard/Unboundr/mods/`
- Bawa data game Ocarina of Time milikmu sendiri yang didukung; ROM dan arsip
  game tidak disertakan.
- Daftar fitur lengkap dan riwayatnya: [CHANGELOG.md](CHANGELOG.md)

## Unduhan — dua varian APK, satu file mod

| File | Isinya | Cara pasang |
| --- | --- | --- |
| `Unboundr-no-inject_arm64.apk` | APK host **tanpa** ReDemake bawaan (branch `redemake/o2r`) | Pasang APK, lalu taruh `redemake.o2r` di `/sdcard/Unboundr/mods/` dan restart. Tanpa file mod, game-nya Unbound vanilla (selain izin mic). |
| `Unboundr-inject_arm64.apk` | APK host dengan ReDemake **tertanam** (branch `redemake/apk`) | Pasang APK saja. Tidak perlu file mod. |
| `redemake.o2r` (+ `redemake.o2r.sha256`) | File mod ReDemake untuk APK no-inject | Salin ke `/sdcard/Unboundr/mods/`, restart, aktifkan di Mod Menu. |

Kedua APK membawa fitur ReDemake dan identitas yang sama; bedanya hanya cara
pengiriman (file mod terpisah vs tertanam). Jangan pasang artefak
`Unbound-Support`.

## Fitur ReDemake

- **Binding modern** — A interaksi/roll (tahan setelah roll untuk sprint),
  B simpan item/menghindar/kembali, X serangan, Y lompat, LT/L2 lock-on dengan
  shield otomatis, RB/R1 shield manual, RT/R2 ketuk untuk item pojok dan tahan
  untuk membidik, LB ring quick-switch (analog memutarnya), item D-pad
  menggantikan tombol C, Select ketuk Map / tahan Journal, Start ketuk Pause /
  tahan Debug. Profil: ReDemake, Classic, GameCube, Custom.
- **Pause bertab** gaya ReDemake original, dengan Journal menggantikan Options:
  ketuk item/equipment untuk memakai, ketuk Save/Load, Back/OK kontekstual.
- **Journal** dengan panduan Main/Side Quest dan progres koleksi langsung.
- **Auto HUD** — ikon tombol mengikuti binding aktif dan layout
  Xbox/PlayStation/Switch; slot item pojok adalah RT/R2/ZR, tidak pernah RS
  (RS tetap kamera).
- **Kontrol sentuh** — ReDemake adalah gaya sentuh kelima di samping gaya
  linkzenic (Classic/N64/GameCube/Modern tetap seperti upstream), dengan tombol
  Aim/Map/Journal/Navi dan sentuh native di pause. Edit Layout bisa memindah,
  mengubah ukuran, dan menyembunyikan kontrol.
- **Mic ocarina** — senandungkan atau mainkan nada secara langsung, nada demi
  nada; pengaturan tetap bisa dibuka saat bermain, Back menyimpan ocarina.
  Hanya indikator mic sistem Android yang ditampilkan.
- **Sprint**, file-select emas, ring quick-switch, dan tab pengaturan ReDemake
  di samping Enhancements (Settings → Enhancements → ReDemake).
- **Bahasa Indonesia** bisa dipilih di Settings → General → Language; Journal,
  dialog, pause, dan file select mengikutinya.
- **NEI-Store** — katalog skijer dan katalog mod Android terverifikasi milik
  linkzenic digabung di dalam game, jadi update mod Android masuk tanpa APK
  baru. ReDemake sendiri terdaftar di store sebagai bawaan Unboundr.
- **Android TV** entri launcher leanback dan banner (arm64; build TV 32-bit
  terpisah ada di branch `tv/armeabi-v7a`).

## Screenshot

| Auto HUD | Pause bertab | Journal |
| --- | --- | --- |
| ![Auto HUD](docs/images/hud.svg) | ![Pause bertab](docs/images/tabbed-pause.svg) | ![Journal](docs/images/journal.svg) |
| **Mic ocarina** | **Kontrol sentuh** | **File select** |
| ![Mic ocarina](docs/images/mic-ocarina.svg) | ![Kontrol sentuh](docs/images/touch-controls.svg) | ![File select](docs/images/file-select.svg) |
| **Pengaturan ReDemake** | **Pengaturan Sprint** | **NEI-Store** |
| ![Pengaturan ReDemake](docs/images/redemake-settings.svg) | ![Pengaturan Sprint](docs/images/sprint-settings.svg) | ![NEI-Store placeholder](docs/images/nei-store.svg) |

Batasan yang diketahui: interpolasi 60 fps menggambar tiga sub-frame penuh per
tick 20 Hz, jadi 40 fps adalah pengaturan mulus di kebanyakan ponsel (turunkan
resolusi internal, MSAA 1 sudah mati, Match Refresh Rate mati). Build CI hijau
hanya membuktikan compile/packaging; perilaku di device dibuktikan lewat tes.

---

## Tentang basis Unbound

[Unbound](https://github.com/skijer/Shipwright/tree/unbound-modapi) memperluas
Ship of Harkinian dengan framework modding untuk perubahan gameplay, item
custom, aktor, dunia, dan lainnya. Port Android-nya mencakup fitur modding
tersebut, dukungan controller, kontrol sentuh, dan menu yang disesuaikan untuk
Android.

### Persiapan Android

Kamu memerlukan perangkat Android ARM 64-bit dengan Android 7.0 atau lebih
baru, data game Ocarina of Time milikmu sendiri yang didukung, dan controller
atau kontrol sentuh bawaan.

1. Pasang APK Android dan berikan akses penyimpanan yang diminta saat setup.
2. Ikuti panduan setup data game, atau taruh `oot.o2r` yang kompatibel di
   folder data pilihanmu.
3. Buka game, atur kontrol, dan buat file save.

Unboundr memakai folder data `/sdcard/Unboundr` secara default. Save ada di
folder `Save`-nya; mod pengguna masuk ke `mods`. ROM OoT original dan arsip
game dasar tidak disertakan dengan aplikasi.

### Mod dan NEI-Store

**NEI-Store** di dalam game memakai katalog upstream skijer yang digabung
dengan katalog mod Android terverifikasi milik linkzenic. Mod gameplay
membutuhkan build Android yang kompatibel dengan port ini; binary mod Windows,
Linux, atau macOS tidak akan jalan di Android meskipun dikemas sebagai `.o2r`.
Kamu juga bisa menaruh paket mod Android yang kompatibel di folder `mods`,
lalu tutup dan buka lagi aplikasinya.

Paket tekstur dan model Ship of Harkinian yang kompatibel bisa ditaruh di
`mods`, termasuk OoT Reloaded dan paket 3DS opsional. Mod yang aktif di urutan
atas daftar mempunyai prioritas lebih tinggi; restart aplikasi setelah mengubah
paket atau urutannya.

### Kredit

Harbour Masters (Ship of Harkinian), skijer (framework mod Unbound dan Mod
SDK), linkzenic (port Android/iOS/tvOS dan katalog mod Android terverifikasi),
BluetufieBugado (referensi Shipwright-ReDemake original), dan para pembuat mod,
tekstur, serta model original. Perubahan ReDemake/Unboundr adalah milik RaynnCH.
