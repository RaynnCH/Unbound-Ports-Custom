#ifdef _WIN32
#include <Windows.h>
#include <winuser.h>
#include <shlwapi.h>
#pragma comment(lib, "Shlwapi.lib")
#endif
#include "Extract.h"
#include "TorchExtract.h"
#if !defined(__IOS__)
#include "portable-file-dialogs.h"
#endif
#include "spdlog/spdlog.h"
#include <ship/utils/binarytools/BitConverter.h>
#include "soh/ShipUtils.h"
#include "variables.h"

#ifdef __ANDROID__
#include <SDL2/SDL.h>
#include <jni.h>
#include "soh/AndroidSetupTiming.h"
#include <condition_variable>
#include <mutex>

static std::string AndroidDefinitions(const char* variant) {
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    if (!env) return {};
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!activity) return {};
    jclass cls = env->GetObjectClass(activity);
    jmethodID method = env->GetMethodID(cls, "prepareRomDefinitions", "(Ljava/lang/String;)Ljava/lang/String;");
    jstring key = env->NewStringUTF(variant);
    auto result = method ? static_cast<jstring>(env->CallObjectMethod(activity, method, key)) : nullptr;
    std::string path;
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
    } else if (result) {
        const char* utf = env->GetStringUTFChars(result, nullptr);
        if (utf) {
            path = utf;
            env->ReleaseStringUTFChars(result, utf);
        }
        env->DeleteLocalRef(result);
    }
    env->DeleteLocalRef(key);
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
    return path;
}

static std::mutex androidPickerMutex;
static std::condition_variable androidPickerReady;
static bool androidPickerPending = false;
static std::string androidPickedPath;

extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_nativeHandleSelectedFile(
    JNIEnv* env, jobject, jstring path) {
    std::lock_guard<std::mutex> lock(androidPickerMutex);
    androidPickedPath.clear();
    if (path) {
        const char* utf = env->GetStringUTFChars(path, nullptr);
        if (utf) {
            androidPickedPath = utf;
            env->ReleaseStringUTFChars(path, utf);
        }
    }
    androidPickerPending = false;
    androidPickerReady.notify_one();
}
#endif

#ifdef unix
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#if defined(_MSC_VER)
#define UNREACHABLE __assume(0)
#elif __llvm__
#define UNREACHABLE __builtin_assume(0)
#else
#define UNREACHABLE __builtin_unreachable();
#endif

#include <stdlib.h>

#include <SDL2/SDL_messagebox.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <filesystem>
#include <utility>
#include <vector>
#include <string>

enum class ButtonId : int {
    YES,
    NO,
    FIND,
};

void Extractor::ShowErrorBox(const char* title, const char* text) {
#ifdef _WIN32
    MessageBoxA(nullptr, text, title, MB_OK | MB_ICONERROR);
#else
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, text, nullptr);
#endif
}

void Extractor::ShowSizeErrorBox() const {
    std::unique_ptr<char[]> boxBuffer = std::make_unique<char[]>(mCurrentRomPath.size() + 100);
    snprintf(boxBuffer.get(), mCurrentRomPath.size() + 100,
             "The rom file %s was not a valid size. Was %zu MB, expecting 32, 54, or 64MB.", mCurrentRomPath.c_str(),
             mCurRomSize / RomInfo::MB_BASE);
    ShowErrorBox("Invalid Rom Size", boxBuffer.get());
}

void Extractor::ShowCrcErrorBox() const {
    ShowErrorBox("Rom CRC invalid",
                 "Rom CRC did not match the list of known compatible roms. Please find another.\n\n"
                 "Visit https://ship.equipment/ to validate your ROM and see a list of compatible versions");
}

void Extractor::ShowCompressedErrorBox() const {
    ShowErrorBox("File is Compressed", "The selected file appears to be compressed. Please extract before using.");
}

int Extractor::ShowRomPickBox(uint32_t verCrc) const {
    std::unique_ptr<char[]> boxBuffer = std::make_unique<char[]>(mCurrentRomPath.size() + 100);
    SDL_MessageBoxData boxData = { 0 };
    SDL_MessageBoxButtonData buttons[3] = { { 0 } };
    int ret;

    buttons[0].buttonid = 0;
    buttons[0].text = "Yes";
    buttons[0].flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
    buttons[1].buttonid = 1;
    buttons[1].text = "No";
    buttons[1].flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
    buttons[2].buttonid = 2;
    buttons[2].text = "Find ROM";
    boxData.numbuttons = 3;
    boxData.flags = SDL_MESSAGEBOX_INFORMATION;
    boxData.message = boxBuffer.get();
    boxData.title = "Rom Detected";
    boxData.window = nullptr;

    boxData.buttons = buttons;
    snprintf(boxBuffer.get(), mCurrentRomPath.size() + 100,
             "Rom detected: %s, Header CRC32: %8X. It appears to be: %s. Use this rom?", mCurrentRomPath.c_str(),
             verCrc, RomInfo::VersionName(verCrc));

    SDL_ShowMessageBox(&boxData, &ret);
    return ret;
}

int Extractor::ShowYesNoBox(const char* title, const char* box) {
    int ret;
#ifdef _WIN32
    ret = MessageBoxA(nullptr, box, title, MB_YESNO | MB_ICONQUESTION);
#else
    SDL_MessageBoxData boxData = { 0 };
    SDL_MessageBoxButtonData buttons[2] = { { 0 } };

    buttons[0].buttonid = IDYES;
    buttons[0].text = "Yes";
    buttons[0].flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
    buttons[1].buttonid = IDNO;
    buttons[1].text = "No";
    buttons[1].flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
    boxData.numbuttons = 2;
    boxData.flags = SDL_MESSAGEBOX_INFORMATION;
    boxData.message = box;
    boxData.title = title;
    boxData.buttons = buttons;
    SDL_ShowMessageBox(&boxData, &ret);
#endif
    return ret;
}

void Extractor::SetRomInfo(const std::string& path) {
    mCurrentRomPath = path;
    mCurRomSize = GetCurRomSize();
}

void Extractor::FilterRoms(std::vector<std::string>& roms, RomSearchMode searchMode) {
    std::vector<std::string>::iterator it = roms.begin();

    while (it != roms.end()) {
        std::string rom = *it;
        SetRomInfo(rom);

        // Skip. We will handle rom size errors later on after filtering
        if (!ValidateRomSize()) {
            it++;
            continue;
        }

        ReadRom();

        // Rom doesn't claim to be valid
        // Game type doesn't match search mode
        if (!RomInfo::IsKnownVersion(GetRomVerCrc()) || (searchMode == RomSearchMode::Vanilla && IsMasterQuest()) ||
            (searchMode == RomSearchMode::MQ && !IsMasterQuest())) {
            it = roms.erase(it);
            continue;
        }

        it++;
    }
}

// Dumps come as .z64, .n64 or .v64, in either letter case.
static bool IsRomFileName(const std::filesystem::path& file) {
    std::string extension = file.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return extension == ".z64" || extension == ".n64" || extension == ".v64";
}

void Extractor::GetRoms(std::vector<std::string>& roms) {
#ifdef _WIN32
    WIN32_FIND_DATAA ffd;
    std::string search = std::string(mSearchPath + "\\*");
    HANDLE h = FindFirstFileA(search.c_str(), &ffd);

    do {
        if (!(ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            if (IsRomFileName(ffd.cFileName)) {
                roms.push_back(mSearchPath + "\\" + ffd.cFileName);
            }
        }
    } while (FindNextFileA(h, &ffd) != 0);
    // if (h != nullptr) {
    //    CloseHandle(h);
    //}
#elif defined(__IOS__)
    std::error_code error;
    std::filesystem::directory_iterator iterator(mSearchPath, error);
    const std::filesystem::directory_iterator end;
    while (!error && iterator != end) {
        std::error_code entryError;
        if (!iterator->is_directory(entryError) && !entryError) {
            const auto extension = iterator->path().extension();
            if (extension == ".n64" || extension == ".z64" || extension == ".v64") {
                roms.push_back(iterator->path().string());
            }
        }
        iterator.increment(error);
    }
#elif unix
    // Open the directory of the app.
    DIR* d = opendir(mSearchPath.c_str());
    struct dirent* dir;

    if (d != NULL) {
        // Go through each file in the directory
        while ((dir = readdir(d)) != NULL) {
            struct stat path;
            std::string fullPath = mSearchPath + "/" + dir->d_name;

            // Check if current entry is not folder
            if (stat(fullPath.c_str(), &path) == 0 && S_ISREG(path.st_mode)) {
                if (IsRomFileName(dir->d_name)) {
                    roms.push_back(fullPath);
                }
            }
        }
    }
    closedir(d);
#else
    for (const auto& file : std::filesystem::directory_iterator(mSearchPath)) {
        if (file.is_directory()) {
            continue;
        }
        if (IsRomFileName(file.path())) {
            roms.push_back((file.path()));
        }
    }
#endif
}

bool Extractor::GetRomPathFromBox() {
#ifdef _WIN32
    OPENFILENAMEA box = { 0 };
    char nameBuffer[512];
    nameBuffer[0] = 0;

    box.lStructSize = sizeof(box);
    box.lpstrFile = nameBuffer;
    box.nMaxFile = sizeof(nameBuffer) / sizeof(nameBuffer[0]);
    box.lpstrTitle = "Open Rom";
    box.Flags =
        OFN_NOCHANGEDIR | OFN_ENABLESIZING | OFN_FILEMUSTEXIST | OFN_LONGNAMES | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    box.lpstrFilter = "N64 Roms\0*.z64;*.v64;*.n64\0\0";
    if (!GetOpenFileNameA(&box)) {
        DWORD err = CommDlgExtendedError();
        // GetOpenFileName will return 0 but no error is set if the user just closes the box.
        if (err != 0) {
            const char* errStr = nullptr;
            switch (err) {
                case FNERR_BUFFERTOOSMALL:
                    errStr = "Path buffer too small. Move file closer to root of your drive";
                    break;
                case FNERR_INVALIDFILENAME:
                    errStr = "File name for rom provided is invalid.";
                    break;
                case FNERR_SUBCLASSFAILURE:
                    errStr = "Failed to open a filebox because there is not enough RAM to do so.";
                    break;
            }
            MessageBoxA(nullptr, "Box Error", errStr, MB_OK | MB_ICONERROR);
            return false;
        }
    }
    // The box was closed without something being selected.
    if (nameBuffer[0] == 0) {
        return false;
    }
    mCurrentRomPath = nameBuffer;
#elif defined(__ANDROID__)
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !activity) {
        return false;
    }
    jclass cls = env->GetObjectClass(activity);
    jmethodID picker = env->GetMethodID(cls, "openFilePicker", "()V");
    {
        std::lock_guard<std::mutex> lock(androidPickerMutex);
        androidPickedPath.clear();
        androidPickerPending = true;
    }
    if (picker && !env->ExceptionCheck()) {
        env->CallVoidMethod(activity, picker);
    }
    bool failed = !picker || env->ExceptionCheck();
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
    }
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
    if (failed) {
        std::lock_guard<std::mutex> lock(androidPickerMutex);
        androidPickerPending = false;
        return false;
    }
    std::unique_lock<std::mutex> lock(androidPickerMutex);
    androidPickerReady.wait(lock, [] { return !androidPickerPending; });
    if (androidPickedPath.empty()) {
        return false;
    }
    mCurrentRomPath = androidPickedPath;
#elif defined(__IOS__)
    // Apple mobile imports ROMs through Files or the local-network transfer service.
    return false;
#else
    if (!pfd::settings::available()) {
        std::string msg =
            "No file picker was found on your system. Ship of Harkinian needs one of these to select a ROM:\n\n"
            "  - GNOME, Xfce, Cinnamon and other GTK desktops: install \"zenity\"\n"
            "  - KDE Plasma: install \"kdialog\"\n\n"
            "On other distributions or window managers, search your package manager.\n\n"
            "Alternatively, place your ROM in:\n" +
            mSearchPath + "\nand restart.";
        ShowErrorBox("File Picker Unavailable", msg.c_str());
        return false;
    }

    auto selection = pfd::open_file("Select a file", mSearchPath, { "N64 Roms", "*.z64 *.n64 *.v64" }).result();

    if (selection.empty()) {
        return false;
    }

    mCurrentRomPath = selection[0];
#endif
    mCurRomSize = GetCurRomSize();
    return true;
}

// Reads mCurrentRomPath into mRomData, converting v64/n64 to big-endian.
bool Extractor::ReadRom() {
    std::ifstream inFile(mCurrentRomPath, std::ios::in | std::ios::binary);
    if (!inFile.is_open()) {
        return false;
    }

    mRomData.resize(mCurRomSize);
    inFile.read((char*)mRomData.data(), mCurRomSize);
    BitConverter::RomToBigEndian(mRomData.data(), mCurRomSize);
    mRomVerCrc = RomInfo::HeaderCrc(mRomData.data(), mRomData.size());
    return true;
}

uint32_t Extractor::GetRomVerCrc() const {
    return mRomVerCrc;
}

size_t Extractor::GetCurRomSize() const {
    return std::filesystem::file_size(mCurrentRomPath);
}

bool Extractor::ValidateAndFixRom() {
    return RomInfo::MatchesKnownDump(mRomData.data(), mCurRomSize);
}

// The file box will only allow selecting an n64 rom but typing in the file name will allow selecting anything.
bool Extractor::ValidateNotCompressed() const {
    return !RomInfo::LooksCompressed(mRomData.data(), mRomData.size());
}

bool Extractor::ValidateRomSize() const {
    return RomInfo::IsValidSize(mCurRomSize);
}

bool Extractor::ValidateRom(bool skipCrcTextBox) {
    if (!ValidateNotCompressed()) {
        ShowCompressedErrorBox();
        return false;
    }
    if (!ValidateRomSize()) {
        ShowSizeErrorBox();
        return false;
    }
    if (!ValidateAndFixRom()) {
        if (!skipCrcTextBox) {
            ShowCrcErrorBox();
        }
        return false;
    }
    return true;
}

bool Extractor::ManuallySearchForRom() {
    if (!GetRomPathFromBox()) {
        return false;
    }

    if (!ReadRom()) {
        return false; // TODO Handle error
    }

    if (!ValidateRom()) {
        return false;
    }

    return true;
}

bool Extractor::ManuallySearchForRomMatchingType(RomSearchMode searchMode) {
    if (!ManuallySearchForRom()) {
        return false;
    }

    char msgBuf[150];
    snprintf(
        msgBuf, 150,
        "The selected rom does not match the expected game type\nExpected type: %s.\n\nDo you want to search again?",
        searchMode == RomSearchMode::MQ ? "Master Quest" : "Vanilla");

    while ((searchMode == RomSearchMode::Vanilla && IsMasterQuest()) ||
           (searchMode == RomSearchMode::MQ && !IsMasterQuest())) {
        int ret = ShowYesNoBox("Wrong Game Type", msgBuf);
        switch (ret) {
            case IDYES:
                if (!ManuallySearchForRom()) {
                    return false;
                }
                continue;
            case IDNO:
                return false;
            default:
                UNREACHABLE;
                break;
        }
    }

    return true;
}

bool Extractor::RunFileStandalone(std::string rom) {
    if (std::filesystem::is_directory(rom)) {
        return false;
    }
    auto file = std::filesystem::path(rom);
    if (!IsRomFileName(file)) {
        return false;
    }
    SetRomInfo(rom);

    if (!ValidateRomSize()) {
        return false;
    }
    ReadRom();

    if (!ValidateRom(true)) {
        return false;
    }

    return true;
}

void Extractor::SetSearchPath(const std::string& path) {
    mSearchPath = path;
}

bool Extractor::Run(std::string searchPath, RomSearchMode searchMode) {
    std::vector<std::string> roms;

    SetSearchPath(searchPath);

    GetRoms(roms);
    FilterRoms(roms, searchMode);

    if (roms.empty()) {
        int ret = ShowYesNoBox("No roms found", "No roms found. Look for one?");

        switch (ret) {
            case IDYES:
                if (!ManuallySearchForRomMatchingType(searchMode)) {
                    return false;
                }
                break;
            case IDNO:
                ShowErrorBox("No rom selected", "No rom selected. Exiting");
                return false;
            default:
                UNREACHABLE;
                break;
        }
    }

    for (const auto& rom : roms) {
        SetRomInfo(rom);

        if (!ValidateRomSize()) {
            ShowSizeErrorBox();
            continue;
        }

        ReadRom();

        int option = ShowRomPickBox(GetRomVerCrc());

        if (option == (int)ButtonId::YES) {
            if (!ValidateRom(true)) {
                if (rom == roms.back()) {
                    ShowCrcErrorBox();
                } else {
                    ShowErrorBox(
                        "Rom CRC invalid",
                        "Rom CRC did not match the list of known compatible roms. Trying the next one...\n\n"
                        "Visit https://ship.equipment/ to validate your ROM and see a list of compatible versions");
                }
                continue;
            }
            break;
        } else if (option == (int)ButtonId::FIND) {
            if (!ManuallySearchForRomMatchingType(searchMode)) {
                return false;
            }
            break;
        } else if (option == (int)ButtonId::NO) {
            if (rom == roms.back()) {
                ShowErrorBox("No rom provided", "No rom provided. Exiting");
                return false;
            }
            continue;
        }
        break;
    }
    return true;
}

bool Extractor::IsMasterQuest() const {
    return RomInfo::IsMasterQuest(GetRomVerCrc());
}

const char* Extractor::GetTorchVersionDir() const {
    const char* dir = RomInfo::TorchVersionDir(GetRomVerCrc());
    if (dir == nullptr) {
        // We should never be in a state where this path happens.
        UNREACHABLE;
    }
    return dir;
}

std::string Extractor::Mkdtemp() {
#ifdef __ANDROID__
    const char* internalStorage = SDL_AndroidGetInternalStoragePath();
    if (!internalStorage) {
        throw std::runtime_error("Android extraction storage is unavailable");
    }
    std::string temp_dir = internalStorage;
#else
    std::string temp_dir = std::filesystem::temp_directory_path().string();
#endif

    // create 6 random alphanumeric characters
    static const char charset[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";

    char randchr[7];
    for (int i = 0; i < 6; i++) {
        randchr[i] = charset[ShipUtils::Random(0, sizeof(charset) - 1)];
    }
    randchr[6] = '\0';

    std::string tmppath = temp_dir + "/extractor-" + randchr;
    if (!std::filesystem::create_directory(tmppath)) {
        throw std::runtime_error("Temporary extraction directory already exists");
    }
    return tmppath;
}

static void MessageboxWorker();

bool Extractor::CallTorch(std::string installPath, std::string exportdir, std::atomic<size_t>* extractCount,
                          std::atomic<size_t>* totalExtract) {
    char portVersion[18]; // 5 digits for int16_max (x3) + separators + terminator
    snprintf(portVersion, 18, "%d.%d.%d", gBuildVersionMajor, gBuildVersionMinor, gBuildVersionPatch);

#ifdef __ANDROID__
    std::string srcDir = AndroidDefinitions(GetTorchVersionDir());
    if (srcDir.empty()) return false;
    auto extractStart = std::chrono::steady_clock::now();
#else
    std::string srcDir = std::filesystem::absolute(installPath).string() + "/assets";
#endif
    exportdir = std::filesystem::absolute(exportdir).string();
    mExtractionError.clear();
    std::error_code ec;
    *totalExtract = SohTorch::CountAssetFiles(srcDir + "/" + GetTorchVersionDir());
    *extractCount = 0;
    if (!std::filesystem::is_regular_file(srcDir + "/config.yml", ec) || *totalExtract == 0) {
        mExtractionError = "E01: Missing extractor files for " + std::string(GetTorchVersionDir()) +
                           ".\nRestore the app's support files and retry.";
        return false;
    }
    std::string tempdir;
    try {
        tempdir = Mkdtemp();
    } catch (const std::exception& error) {
        SPDLOG_ERROR("Temporary extraction directory: {}", error.what());
        mExtractionError = "E02: Cannot create temporary files.\nCheck free space on internal storage.";
        return false;
    }

    // MQ debug dumps only hold 54MB of data, the rest is dump-specific padding, and some have
    // the region byte changed. Trim and restore it so every dump matches the one config.yml hash.
    if (std::string(GetTorchVersionDir()) == "pal_mq_dbg" && mRomData.size() == RomInfo::MB64) {
        mRomData.resize(RomInfo::MB54);
        mRomData[0x3E] = 'P';
    }

    // config.yml decides whether this is oot.o2r or oot-mq.o2r.
    std::string archiveName =
        SohTorch::Extract(std::move(mRomData), srcDir, tempdir, portVersion, extractCount, &mExtractionError);
#ifdef __ANDROID__
    AndroidRecordSetupDuration("Torch extraction", extractStart);
    auto finalizeStart = std::chrono::steady_clock::now();
#endif
    bool success = !archiveName.empty();

    if (success) {
        // Stage beside the destination. A failed copy must not look like a completed archive on retry.
        const auto destination = std::filesystem::path(exportdir) / archiveName;
        const auto staging = destination.string() + "." + std::filesystem::path(tempdir).filename().string() + ".tmp";
        const bool copied = std::filesystem::copy_file(std::filesystem::path(tempdir) / archiveName, staging, ec);
        if (copied) {
            std::filesystem::rename(staging, destination, ec);
        }
        if (ec) {
            SPDLOG_ERROR("Failed to copy {} to {}: {}", archiveName, exportdir, ec.message());
            mExtractionError = "E05: Could not save " + archiveName + " (" + std::to_string(ec.value()) +
                               ").\n" + ec.message() + "\nCheck free space and folder permissions.";
            if (ec != std::errc::file_exists || copied) {
                std::error_code cleanupError;
                std::filesystem::remove(staging, cleanupError);
            }
            success = false;
        }
    }

    std::filesystem::remove_all(tempdir, ec);
#ifdef __ANDROID__
    AndroidRecordSetupDuration("Archive finalization", finalizeStart);
#endif

    return success;
}

static void MessageboxWorker() {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Extracting",
                             "Extraction will now begin in the background.\n\nPlease be patient for the process to "
                             "finish. Do not close the main program.",
                             nullptr);
}
