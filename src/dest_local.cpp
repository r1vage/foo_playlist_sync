#include "dest_fs.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <stdexcept>
#include <string>

namespace psync {

	namespace {

		bool getAttrs(const std::wstring& path, WIN32_FILE_ATTRIBUTE_DATA& d) {
			return GetFileAttributesExW(longPath(path).c_str(), GetFileExInfoStandard, &d) != 0;
		}

		void clearProtection(const std::wstring& path) {
			DWORD a = GetFileAttributesW(longPath(path).c_str());
			const DWORD mask = FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM;
			if (a != INVALID_FILE_ATTRIBUTES && (a & mask)) SetFileAttributesW(longPath(path).c_str(), a & ~mask);
		}

		// Puts a file's data on the disk, so that a pulled cable can't leave a renamed file without its contents.
		DWORD flushFile(const std::wstring& path) {
			HANDLE h = CreateFileW(longPath(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
			if (h == INVALID_HANDLE_VALUE) return GetLastError();
			DWORD e = FlushFileBuffers(h) ? 0 : GetLastError();
			CloseHandle(h);
			return e == ERROR_INVALID_FUNCTION || e == ERROR_NOT_SUPPORTED ? 0 : e; // some network drives can't
		}

		struct CopyCtx { CopyProgress* progress; bool aborted = false; };

		DWORD CALLBACK copyProgressRoutine(LARGE_INTEGER total, LARGE_INTEGER done, LARGE_INTEGER, LARGE_INTEGER,
			DWORD, DWORD, HANDLE, HANDLE, LPVOID data) {
			auto ctx = static_cast<CopyCtx*>(data);
			if (ctx->progress->abortRequested()) { ctx->aborted = true; return PROGRESS_CANCEL; }
			if (total.QuadPart > 0) ctx->progress->setFileProgress(double(done.QuadPart) / double(total.QuadPart));
			return PROGRESS_CONTINUE;
		}

		class LocalFs : public DestFs {
		public:
			explicit LocalFs(std::wstring root) : m_input(std::move(root)) {}

			std::wstring describe() const override { return m_root.empty() ? m_input : m_root; }

			bool openRoot(bool create, bool& rootMissing, std::wstring& err) override {
				rootMissing = false;
				std::wstring r = m_input;
				std::replace(r.begin(), r.end(), L'/', L'\\');
				if (r.size() == 2 && r[1] == L':') r += L'\\'; // Windows takes "E:" for the current folder of that drive
				if (r.rfind(L"\\\\", 0) != 0 && !(r.size() >= 3 && r[1] == L':' && r[2] == L'\\')) {
					err = L"The destination must be a full path such as E:\\Music (got " + m_input + L")";
					return false;
				}
				std::vector<wchar_t> full(32768);
				DWORD n = GetFullPathNameW(r.c_str(), (DWORD)full.size(), full.data(), nullptr);
				if (n == 0 || n >= full.size()) { err = L"Invalid destination folder: " + m_input; return false; }
				r = full.data();
				while (r.size() > 3 && r.back() == L'\\') r.pop_back();
				if (r.size() == 3 && r[1] == L':' && r[2] == L'\\') r.pop_back(); // "E:" - joins add the separator
				m_root = r;

				WIN32_FILE_ATTRIBUTE_DATA d;
				if (getAttrs(m_root + L"\\", d)) {
					if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { err = L"Destination is not a folder: " + m_root; return false; }
					return true;
				}
				const DWORD openErr = GetLastError();
				if (!create) {
					if (openErr == ERROR_FILE_NOT_FOUND || openErr == ERROR_PATH_NOT_FOUND) { rootMissing = true; return true; }
					err = L"Destination is not available (" + sysErrorText(openErr) + L"): " + m_root;
					return false;
				}
				// Create missing folders below the volume root.
				wchar_t vol[MAX_PATH + 1] = {};
				if (!GetVolumePathNameW(m_root.c_str(), vol, MAX_PATH) || !getAttrs(vol, d)) {
					err = L"Destination drive is not available: " + m_root;
					return false;
				}
				std::wstring v = vol;
				while (!v.empty() && v.back() == L'\\') v.pop_back();
				DWORD e = 0;
				if (!createBelow(v, m_root, e)) { err = L"Couldn't create destination folder (" + sysErrorText(e) + L"): " + m_root; return false; }
				return true;
			}

			bool responding() override {
				WIN32_FILE_ATTRIBUTE_DATA d;
				return getAttrs(m_root + L"\\", d);
			}

			DestStat stat(const std::wstring& rel) override {
				DestStat st;
				WIN32_FILE_ATTRIBUTE_DATA d;
				if (getAttrs(full(rel), d)) {
					st.exists = true;
					st.isDir = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
					st.size = ((uint64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow;
					st.mtime = toInt64(d.ftLastWriteTime);
					return st;
				}
				const DWORD e = GetLastError();
				const bool missing = e == ERROR_FILE_NOT_FOUND || e == ERROR_INVALID_NAME || e == ERROR_FILENAME_EXCED_RANGE ||
					(e == ERROR_PATH_NOT_FOUND && responding()); // also the error of an unplugged drive
				if (!missing) throw std::runtime_error("The destination couldn't be read (Windows error " + std::to_string(e) + "). Reconnect it and sync again.");
				return st;
			}

			void listFiles(const std::function<bool(const std::wstring&, uint64_t)>& cb) override {
				std::vector<std::wstring> stack{ L"" };
				while (!stack.empty()) {
					std::wstring relDir = stack.back();
					stack.pop_back();
					WIN32_FIND_DATAW fd;
					HANDLE h = FindFirstFileExW(longPath(full(relDir) + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
					if (h == INVALID_HANDLE_VALUE) continue;
					do {
						std::wstring name = fd.cFileName;
						if (name == L"." || name == L"..") continue;
						if (fd.dwFileAttributes & (FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_REPARSE_POINT)) continue;
						std::wstring rel = relDir.empty() ? name : relDir + L"\\" + name;
						if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
							if (_wcsicmp(name.c_str(), L"System Volume Information") == 0 || _wcsicmp(name.c_str(), L"$RECYCLE.BIN") == 0) continue;
							stack.push_back(rel);
						} else if (!cb(rel, ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow)) {
							FindClose(h);
							return;
						}
					} while (FindNextFileW(h, &fd));
					FindClose(h);
				}
			}

			bool ensureDir(const std::wstring& relDir, std::wstring& err) override {
				DWORD e = 0;
				if (!createBelow(m_root, full(relDir), e)) { err = L"Couldn't create folder: " + sysErrorText(e); return false; }
				return true;
			}

			bool copyIn(const std::wstring& src, uint64_t, const std::wstring& rel, bool replacing, const CopyTimes& times,
				CopyProgress& progress, bool& aborted, std::wstring& err) override {
				aborted = false;
				const std::wstring dst = full(rel);
				const std::wstring tmp = full(tempRel(rel));
				clearProtection(tmp);
				DeleteFileW(longPath(tmp).c_str());

				CopyCtx ctx{ &progress };
				BOOL cancel = FALSE;
				if (!CopyFileExW(longPath(src).c_str(), longPath(tmp).c_str(), copyProgressRoutine, &ctx, &cancel, 0)) {
					DWORD e = GetLastError();
					DeleteFileW(longPath(tmp).c_str());
					if (ctx.aborted || e == ERROR_REQUEST_ABORTED) { aborted = true; return false; }
					err = L"Copy failed: " + sysErrorText(e);
					return false;
				}
				clearProtection(tmp); // copied from the source
				if (DWORD e = flushFile(tmp)) {
					DeleteFileW(longPath(tmp).c_str());
					err = L"Copy failed: " + sysErrorText(e);
					return false;
				}
				if (replacing) clearProtection(dst);
				if (!MoveFileExW(longPath(tmp).c_str(), longPath(dst).c_str(), (replacing ? MOVEFILE_REPLACE_EXISTING : 0) | MOVEFILE_WRITE_THROUGH)) {
					DWORD e = GetLastError();
					DeleteFileW(longPath(tmp).c_str());
					err = (replacing ? L"Couldn't replace the destination file: " : L"Couldn't create the destination file: ") + sysErrorText(e);
					return false;
				}
				// Set times after the rename: NTFS "tunneling" would otherwise give the new file the old creation time.
				HANDLE h = CreateFileW(longPath(dst).c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
					nullptr, OPEN_EXISTING, 0, nullptr);
				if (h != INVALID_HANDLE_VALUE) {
					FILETIME ct, mt;
					if (times.set) { ct = toFileTime(times.ctime); mt = toFileTime(times.mtime); }
					else { GetSystemTimeAsFileTime(&ct); mt = ct; }
					SetFileTime(h, &ct, nullptr, &mt);
					CloseHandle(h);
				}
				return true;
			}

			bool remove(const std::wstring& rel, std::wstring& err) override {
				const std::wstring p = full(rel);
				clearProtection(p);
				if (DeleteFileW(longPath(p).c_str())) return true;
				err = L"Couldn't remove: " + sysErrorText(GetLastError());
				return false;
			}

			bool removeDirIfEmpty(const std::wstring& relDir) override {
				if (relDir.empty()) return false;
				return RemoveDirectoryW(longPath(full(relDir)).c_str()) != 0;
			}

			bool readFile(const std::wstring& rel, std::string& out) override {
				return readSmallFile(full(rel), out);
			}

			bool writeFile(const std::wstring& rel, const std::string& data, bool hidden, std::wstring& err) override {
				const std::wstring p = full(rel);
				const std::wstring tmp = full(tempRel(rel));
				HANDLE h = CreateFileW(longPath(tmp).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
				if (h == INVALID_HANDLE_VALUE) { err = sysErrorText(GetLastError()); return false; }
				DWORD written = 0;
				bool ok = data.empty() || (WriteFile(h, data.data(), (DWORD)data.size(), &written, nullptr) && written == data.size());
				DWORD e = ok ? 0 : GetLastError();
				CloseHandle(h);
				if (ok) { e = flushFile(tmp); ok = e == 0; }
				if (!ok) { DeleteFileW(longPath(tmp).c_str()); err = sysErrorText(e); return false; }
				clearProtection(p);
				if (!MoveFileExW(longPath(tmp).c_str(), longPath(p).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
					e = GetLastError();
					DeleteFileW(longPath(tmp).c_str());
					err = sysErrorText(e);
					return false;
				}
				if (hidden) SetFileAttributesW(longPath(p).c_str(), FILE_ATTRIBUTE_HIDDEN);
				return true;
			}

			bool freeSpace(uint64_t& bytes) override {
				ULARGE_INTEGER f{};
				if (!GetDiskFreeSpaceExW((m_root + L"\\").c_str(), &f, nullptr, nullptr)) return false;
				bytes = f.QuadPart;
				return true;
			}

			bool localPath(const std::wstring& rel, std::wstring& out) override { out = full(rel); return true; }

		private:
			std::wstring full(const std::wstring& rel) const {
				if (rel.empty()) return m_root;
				return m_root + L"\\" + rel;
			}

			static bool createBelow(const std::wstring& base, const std::wstring& dir, DWORD& err) {
				if (dir.size() <= base.size()) return true;
				size_t pos = base.size();
				while (pos < dir.size()) {
					size_t next = dir.find(L'\\', pos + 1);
					if (next == std::wstring::npos) next = dir.size();
					if (!CreateDirectoryW(longPath(dir.substr(0, next)).c_str(), nullptr)) {
						DWORD e = GetLastError();
						if (e != ERROR_ALREADY_EXISTS) { err = e; return false; }
					}
					pos = next;
				}
				return true;
			}

			std::wstring m_input;
			std::wstring m_root;
		};
	}

	std::unique_ptr<DestFs> createLocalFs(const std::wstring& root) { return std::make_unique<LocalFs>(root); }

	bool isMtpPath(const std::wstring& dest) { return _wcsnicmp(dest.c_str(), kMtpPrefix, wcslen(kMtpPrefix)) == 0; }

	std::wstring longPath(const std::wstring& p) {
		if (p.rfind(L"\\\\?\\", 0) == 0) return p;
		if (p.rfind(L"\\\\", 0) == 0) return L"\\\\?\\UNC\\" + p.substr(2);
		return L"\\\\?\\" + p;
	}

	bool readSmallFile(const std::wstring& path, std::string& out) {
		HANDLE h = CreateFileW(longPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
		if (h == INVALID_HANDLE_VALUE) return false;
		LARGE_INTEGER sz;
		bool ok = GetFileSizeEx(h, &sz) && sz.QuadPart < (100ll << 20);
		if (ok) {
			out.resize((size_t)sz.QuadPart);
			DWORD got = 0;
			ok = out.empty() || (ReadFile(h, out.data(), (DWORD)out.size(), &got, nullptr) && got == out.size());
		}
		CloseHandle(h);
		return ok;
	}

	FILETIME toFileTime(int64_t v) {
		FILETIME ft;
		ft.dwLowDateTime = (DWORD)((uint64_t)v & 0xFFFFFFFF);
		ft.dwHighDateTime = (DWORD)((uint64_t)v >> 32);
		return ft;
	}

	int64_t toInt64(const FILETIME& ft) { return (int64_t)(((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime); }

	std::wstring parentRel(const std::wstring& rel) {
		auto pos = rel.find_last_of(L'\\');
		return pos == std::wstring::npos ? std::wstring() : rel.substr(0, pos);
	}

	std::wstring tempRel(const std::wstring& rel) {
		// Names are limited to 255 characters on Windows drives and 255 UTF-8 bytes on Android.
		const size_t limit = 255 - wcslen(kTempSuffix);
		std::wstring s = rel;
		const size_t leaf = s.find_last_of(L'\\') + 1; // 0 when there is no folder
		while (WideCharToMultiByte(CP_UTF8, 0, s.c_str() + leaf, (int)(s.size() - leaf), nullptr, 0, nullptr, nullptr) > (int)limit) s.pop_back();
		if (!s.empty() && IS_HIGH_SURROGATE(s.back())) s.pop_back();
		return s + kTempSuffix;
	}

	std::wstring sysErrorText(unsigned long code) {
		wchar_t* buf = nullptr;
		DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
			nullptr, code, 0, (LPWSTR)&buf, 0, nullptr);
		std::wstring s;
		if (n && buf) {
			s.assign(buf, n);
			LocalFree(buf);
			while (!s.empty() && (s.back() == L'\r' || s.back() == L'\n' || s.back() == L' ' || s.back() == L'.')) s.pop_back();
		} else {
			wchar_t hex[32];
			swprintf_s(hex, L"Error 0x%08lX", code);
			s = hex;
		}
		return s;
	}
}
