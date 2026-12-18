/*

   Fully workable FLTK interactive terminal based on
   an improved 'Fl_Terminal' widget.

   (c) 2026 wcout

   It is running many applications like editors (vim) and
   tools like w3m or btop nearly perfectly.

   Initially written for Linux only, but later made
   cross platform using Google Gemini (and much rework!).

   Under Windows (tested only on WIN11), it uses a reader thread
   to fetch the output to the terminal without blocking UI.
   On Linux/macOs it uses the Fl::add_fd() callback mechanism.

*/

// --✂----------------------Fl_PTY_Terminal.H-------------------------------
//
// Fl_PTY_Terminal - A pseudo terminal widget for Fast Light Tool Kit (FLTK).
//
#ifndef Fl_PTY_Terminal_H
#define Fl_PTY_Terminal_H

#include <FL/Fl_Terminal.H>
// OS-specific includes & globals
#ifdef _WIN32
#include <windows.h>
#if defined(NTDDI_VERSION) && (NTDDI_VERSION >= 0x0A000006)
// WINAPI CreatePseudoConsole() exists from Windows 10/RS5 (10/2018) or higher
#define HAS_PSEUDO_CONSOLE 1
#else // NTDDI_VERSION not defined or too low
#define HAS_PSEUDO_CONSOLE 0
DECLARE_HANDLE(HPCON);
#pragma message("WARNING: PTY functionality not available (needs WIN10 >= RS5)")
#endif
#else // Linux, macOS
#define HAS_PSEUDO_CONSOLE 1
#include <stdlib.h>
#endif

// PTY terminal class with resize logic
class Fl_PTY_Terminal : public Fl_Terminal {
public:
  enum Fl_PTY_Terminal_Callback_Reason {
    FL_REASON_PTY_STOPPED = FL_REASON_TERM_USER
  };
  Fl_PTY_Terminal(int x, int y, int w, int h, const char* l = nullptr);
  ~Fl_PTY_Terminal();
#ifndef _WIN32
private:
  void onRead(int fd_, void *data_);
  static void pty_read_callback(int fd_, void *data);
#else
  static DWORD WINAPI ChildReaderThread(LPVOID lpParam);
  static VOID CALLBACK WaitCallback(PVOID lpParameter, BOOLEAN TimerOrWaitFired);
#endif
  int handle_dnd(int event);
  int handle_paste(const std::string &text);
  static void resize_cb(void *d) { ((Fl_PTY_Terminal *)d)->resize_post_processing(); }
  void resize_post_processing();
protected:
  void write_pty(const char *buf_, size_t len);
  bool init();
  void quit();
  void reset() override;
  void set_pty_size();
  virtual void notify(int reason, const std::string &buf = "") {}
public:
  void dump(const char *buf, size_t n);
  void input(const std::string& buffer);
  void send_pty(const char *buf_) override;
  int handle(int event) override;
  void toggle_default_colors();
  void resize(int X, int Y, int W, int H) override;
  void command(const char *cmd_);
  void logging(int level, FILE *logfile = stderr) {
    log_ = level;
    logfile_ = logfile;
  }
  bool inited() const { return inited_; }
  /**
    Flag that toggles 'snap to character grid' after a resize
    Initially false, because application must be prepared for that.
  */
  void snap(bool v) { snap_ = v; }
private:
  int    pty_master_fd_ = -1;
  bool   inited_        = false;
  int    log_           = 0;
  FILE * logfile_       = stderr;
  bool   snap_          = false;
#ifdef _WIN32
  HANDLE _hPipeInWrite = INVALID_HANDLE_VALUE;
  HANDLE _hPipeOutRead = INVALID_HANDLE_VALUE;
  HANDLE _hWaitHandle  = INVALID_HANDLE_VALUE;
  HPCON _hPC = nullptr;
public:
  HANDLE readPipe() const {
    return _hPipeOutRead;
  }
#endif
};
#endif

// --snip--✂----------------Fl_PTY_Terminal.H-------------------------------

#if HAS_PSEUDO_CONSOLE

// --✂----------------------Fl_PTY_Terminal.cxx-----------------------------
//
// Fl_PTY_Terminal - A pseudo terminal widget for Fast Light Tool Kit (FLTK).
//
//UNCOMMENT --> #include <FL/Fl_PTY_Terminal.H>
#ifdef _WIN32
#include <wincon.h>
#include <io.h>
#include <fcntl.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/ioctl.h>
#include <errno.h>
#endif
#include <FL/fl_draw.H> // fl_width()

////////////////////////////////////////////////////////////////////////////////////////////////
//  PTY terminal class with resize logic implementation
////////////////////////////////////////////////////////////////////////////////////////////////
Fl_PTY_Terminal::Fl_PTY_Terminal(int x, int y, int w, int h, const char* l/* = nullptr*/) :
  Fl_Terminal(x, y, w, h, l) {
  inited_ = init();
  if (inited_) {
#ifndef _WIN32
    Fl::add_fd(pty_master_fd_, FL_READ, pty_read_callback, this);
#endif
  }
  reset();
}

void Fl_PTY_Terminal::reset() {
  // turn on "dynamic" colors for cursor and selection
  dynamic_cursor_color(true);
  dynamic_selection_color(true);
  set_cursor_style(1); // block blinking
}

Fl_PTY_Terminal::~Fl_PTY_Terminal() {
  Fl::remove_timeout(resize_cb, this);
#ifdef _WIN32
#if HAS_PSEUDO_CONSOLE
  if (_hPC) {
    ClosePseudoConsole(_hPC);
  }
#endif // HAS_PSEUDO_CONSOLE
  if (_hWaitHandle != INVALID_HANDLE_VALUE) {
    CloseHandle(_hWaitHandle);
  }
  if (_hPipeInWrite != INVALID_HANDLE_VALUE) {
    CloseHandle(_hPipeInWrite);
  }
  if (_hPipeOutRead != INVALID_HANDLE_VALUE) {
    CloseHandle(_hPipeOutRead);
  }
#else
  if (pty_master_fd_ >= 0) {
    ::close(pty_master_fd_);
  }
#endif
}

void Fl_PTY_Terminal::dump(const char *buf, size_t n) {
  static const char BOLD[] = "\033[1m";
  static const char TEXT[] = "\033[90m";
  static const char HEX[] = "\033[31m";
  static const char CTRL[] = "\033[1m\033[32m";
  static const char OFF[] = "\033[0m";

  for (size_t i = 0; i < n; i++) {
    unsigned int c = (unsigned char)buf[i];
    if (c == 27) {
      fprintf(logfile_, "%s\\e%s", BOLD, OFF);
    } else if (c >= ' ' && c <= 127) {
      fprintf(logfile_, "%s%c%s", TEXT, c, OFF);
    } else {
      switch (c) {
        case '\r':
          fprintf(logfile_, "%s\\r%s", CTRL, OFF);
          break;
        case '\n':
          fprintf(logfile_, "%s\\n%s", CTRL, OFF);
          break;
        case '\a':
          fprintf(logfile_, "%s\\a%s", CTRL, OFF);
          break;
        case '\t':
          fprintf(logfile_, "%s\\t%s", CTRL, OFF);
          break;
        default:
          fprintf(logfile_, "%s\\x%02X%s", HEX, (unsigned char)c, OFF);
      }
    }
  }
  fprintf(logfile_, "\n");
}

void Fl_PTY_Terminal::write_pty(const char *buf, size_t len) {
  if (pty_master_fd_ != -1) {
#ifdef _WIN32
    DWORD bytes_written = 0;
    if (_hPipeInWrite != INVALID_HANDLE_VALUE) {
      WriteFile(_hPipeInWrite, buf, (DWORD)len, &bytes_written, nullptr);
    }
#else
    ssize_t bytes_written = ::write(pty_master_fd_, buf, len);
    if ((int)bytes_written != (int)len) {
      fprintf(stderr, "Write error PTY: %d != %d\n", (int)bytes_written, (int)len);
    }
#endif
  }
}

#ifdef _WIN32
/*static*/
VOID CALLBACK Fl_PTY_Terminal::WaitCallback(PVOID lpParameter, BOOLEAN TimerOrWaitFired) {
  Fl_PTY_Terminal *term = (Fl_PTY_Terminal *)lpParameter;
  term->input("");
}
#endif

bool Fl_PTY_Terminal::init() {
  // Initialize backend
#ifdef _WIN32
  auto enable_VT_mode =[&](void) -> bool {
    // Enable VT mode (Color)
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == INVALID_HANDLE_VALUE) {
      return false;
    }

    DWORD dwMode = 0;
    if (!GetConsoleMode(hOut, &dwMode)) {
      return false;
    }

    dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    SetConsoleMode(hOut, dwMode);
    return true;
  };

  enable_VT_mode();

  // WINDOWS ConPTY
  HANDLE hPipeInRead = INVALID_HANDLE_VALUE;
  HANDLE hPipeOutWrite = INVALID_HANDLE_VALUE;
  SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };

  if (!CreatePipe(&hPipeInRead, &_hPipeInWrite, &sa, 0) ||
      !CreatePipe(&_hPipeOutRead, &hPipeOutWrite, &sa, 0)) {
    return false;
  }

  SetHandleInformation(_hPipeInWrite, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(_hPipeOutRead, HANDLE_FLAG_INHERIT, 0);

#if HAS_PSEUDO_CONSOLE
  COORD size = { 80, 25 };
  HRESULT hr = CreatePseudoConsole(size, hPipeInRead, hPipeOutWrite, 0, &_hPC);
  CloseHandle(hPipeInRead);
  CloseHandle(hPipeOutWrite);

  if (FAILED(hr)) {
    return false;
  }

  STARTUPINFOEXW siEx = { 0 };
  siEx.StartupInfo.cb = sizeof(STARTUPINFOEXW);
  SIZE_T sizeList = 0;
  InitializeProcThreadAttributeList(nullptr, 1, 0, &sizeList);
  siEx.lpAttributeList = (PPROC_THREAD_ATTRIBUTE_LIST)HeapAlloc(GetProcessHeap(), 0, sizeList);
  InitializeProcThreadAttributeList(siEx.lpAttributeList, 1, 0, &sizeList);

  UpdateProcThreadAttribute(siEx.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, _hPC, sizeof(HPCON), nullptr, nullptr);
  siEx.StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
  siEx.StartupInfo.wShowWindow = SW_HIDE;

  PROCESS_INFORMATION pi = { 0 };
  wchar_t cmdPath[] = L"C:\\Windows\\System32\\cmd.exe";

  // For Windows PowerShell
//	wchar_t cmdPath[] = L"powershell.exe -NoLogo -NoExit -Command chcp 65001";

  // Or for PowerShell 7+
//		wchar_t cmdPath[] = L"pwsh.exe -NoLogo -NoExit";

  BOOL success = CreateProcessW(nullptr, cmdPath, nullptr, nullptr, TRUE,
                                EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                                &siEx.StartupInfo, &pi);
  if (!success) {
    return false;
  }

  RegisterWaitForSingleObject(&_hWaitHandle, pi.hProcess, WaitCallback, this, INFINITE, WT_EXECUTEONLYONCE);

  CloseHandle(pi.hThread);

  pty_master_fd_ = 1; // dummy, for code unification

  // Spawn background reader thread
  CreateThread(NULL, 0, ChildReaderThread, this, 0, NULL);

  return true;
#else // HAS_PSEUDO_CONSOLE
  return false;
#endif

#else
  // Use POSIX PTY (macOS/Linux)
  pty_master_fd_ = ::posix_openpt(O_RDWR | O_CLOEXEC | O_NONBLOCK);
  if (pty_master_fd_ < 0) {
    return false;
  }

  if (::grantpt(pty_master_fd_) < 0 || ::unlockpt(pty_master_fd_) < 0) {
    ::close(pty_master_fd_);
    return false;
  }

  char* slave_name = ::ptsname(pty_master_fd_);
  if (!slave_name) {
    ::close(pty_master_fd_);
    return false;
  }

  pid_t pid = ::fork();
  if (pid < 0) {
    ::close(pty_master_fd_);
    return false;
  }

  if (pid == 0) {
    ::setsid();
    int slave_fd = ::open(slave_name, O_RDWR);
    if (slave_fd < 0) {
      std::exit(1);
    }
    ::close(pty_master_fd_);

#ifdef TIOCSCTTY
    ::ioctl(slave_fd, TIOCSCTTY, 0);
#endif

    ::dup2(slave_fd, STDIN_FILENO);
    ::dup2(slave_fd, STDOUT_FILENO);
    ::dup2(slave_fd, STDERR_FILENO);
    ::close(slave_fd);

#ifdef __APPLE__
    ::execl("/bin/zsh", "zsh", "--login", nullptr);
#else
    ::execl("/bin/bash", "bash", "--login", nullptr);
#endif
    std::exit(1);
  }
  return true;
#endif
}

void Fl_PTY_Terminal::quit() {
  append("\n--- shell process stopped ---\n");
  do_callback(this, nullptr, (Fl_Callback_Reason)FL_REASON_PTY_STOPPED);
}

void Fl_PTY_Terminal::input(const std::string& buffer) {
  if (buffer.empty()) {
    quit();
    return;
  }
  size_t bytes_read = buffer.size();
  const char *buf = buffer.c_str();
  if (bytes_read > 0) {
    if (log_ > 1) {
      fprintf(logfile_, "Send %d bytes to terminal:\n", (int)bytes_read);
      dump(buf, bytes_read);
    }
    append_utf8(buf, bytes_read);
  }
}

#ifdef _WIN32
// Background thread loop for reading stdout
/*static*/
DWORD WINAPI Fl_PTY_Terminal::ChildReaderThread(LPVOID lpParam) {
  // Structure to pass data from background thread to FLTK main thread
  struct MessageData {
    Fl_PTY_Terminal *term;
    std::string text;
  };
  Fl_PTY_Terminal *term = reinterpret_cast<Fl_PTY_Terminal *>(lpParam);
  HANDLE hReadPipe = term->readPipe();
  char buffer[4096];
  DWORD bytesRead = 0;

  // Blocks efficiently in kernel mode when no data is available
  while (ReadFile(hReadPipe, buffer, sizeof(buffer) - 1, &bytesRead, NULL) && bytesRead > 0) {
    buffer[bytesRead] = '\0';

    MessageData* msg = new MessageData{ term, std::string(buffer, bytesRead) };

    // Notify FLTK main thread to run fltk_update_callback
    Fl::awake([](void *data) {
      MessageData* msg = reinterpret_cast<MessageData*>(data);
      msg->term->input(msg->text);
      delete msg;
    }, msg);
  }

  // Clean up handle and notify GUI of termination
  CloseHandle(hReadPipe);
  MessageData* msg = new MessageData{ term, "" };
  Fl::awake([](void *data) {
    MessageData* msg = reinterpret_cast<MessageData*>(data);
    msg->term->input(msg->text);
    delete msg;
  }, msg);

  return 0;
}
#else
void Fl_PTY_Terminal::onRead(int fd_, void *data_) {
  char buffer[4096];
  bool process_alive = true;
  int bytes_read = 0;

  // Under macOS/Linux we use POSIX read()
  ssize_t posix_bytes = ::read(fd_, buffer, sizeof(buffer) - 1);
  if (posix_bytes > 0) {
    bytes_read = (int)posix_bytes;
  } else if (posix_bytes == 0 || (posix_bytes < 0 && errno != EAGAIN)) {
    process_alive = false;
  }

  if (bytes_read > 0) {
    buffer[bytes_read] = '\0';
    input(std::string(buffer, bytes_read));
  }

  if (!process_alive) {
    Fl::remove_fd(fd_);
    input("");
  }
}

// Linux pty fd callback
/*static*/
void Fl_PTY_Terminal::pty_read_callback(int fd, void *data) {
  Fl_PTY_Terminal* terminal = static_cast<Fl_PTY_Terminal*>(data);
  terminal->onRead(fd, data);
}
#endif

void Fl_PTY_Terminal::send_pty(const char *buf) {
  int len = strlen(buf);
  if (log_) {
    fprintf(logfile_, "Terminal answer (%d bytes): ", len);
    dump(buf, len);
  }
  write_pty(buf, len);
}

int Fl_PTY_Terminal::handle_paste(const std::string &text) {
  if (text.size() && !alternate_buffer()) {
    if (bracketed_paste()) {
      write_pty("\x1b[200~", 6);
    }
    write_pty(text.c_str(), text.size());
    if (bracketed_paste()) {
      write_pty("\x1b[201~", 6);
    }
    return 1;
  }
  return 0;
}

int Fl_PTY_Terminal::handle_dnd(int event) {
  switch (event) {
    case FL_DND_ENTER:
    case FL_DND_DRAG:
    case FL_DND_RELEASE:
      return Fl::event_inside(this);
    case FL_PASTE:
      return handle_paste(std::string(Fl::event_text(), Fl::event_length()));
  }
  return 0;
}

// Catch Keyboard strokes
int Fl_PTY_Terminal::handle(int event) {
  auto backspace = [&](void) {
    // Send backspace (use DEL instead BS, which seems better accepted)
    char bs = '\x7f';
    write_pty(&bs, 1);
  };

  if (event == FL_KEYDOWN && pty_master_fd_ != -1) {
    // Scroll terminal view to bottom (so input will be seen)
    scrollbar->value(0);

    int key = Fl::event_key();
    int state = Fl::event_state();

    int del;
    if (Fl::compose(del)) {
       if (del) {
         backspace();
       }
       int len = Fl::event_length();
       const char *text = Fl::event_text();
       // Fl_Terminal can't handle character combining via 'Combining Accute Accent' (0xCC81)
       if (len && (!(len == 3 && (uchar)text[1] == 0xCC && (uchar)text[2] == 0x81))) {
         write_pty(text, len);
        redraw_rate(1./10);
       }
       return 1;
    }

    // Catch TAB key for auto completion
    if (key == FL_Tab) {
      char tab_char = '\t';
      write_pty(&tab_char, 1);
      return 1; // 1 signals to FLTK: event processed (prevents focus change)
    }
    // Catch Backspace key (\x08 does not always work)
    if (key == FL_BackSpace) {
      backspace();
      return 1; // 1 signals to FLTK: event processed (prevents focus change)
    }

    // Catch Strg (Ctrl) key combinations (e.g. Strg+C)
    if (state & FL_CTRL) {
      // Keep FLTK zoom keys functional
      if (key == '+' || key == '-' || key == '0') {
        return Fl_Terminal::handle(event);
      }
      if ((key == 'c' || key == 'C') && Fl_Terminal::is_selection()) {
        return Fl_Terminal::handle(event);
      } else if ((key == 'a' || key == 'A') && !alternate_buffer()) {
        return Fl_Terminal::handle(event);
      } else if ((key == 'v' || key == 'V') && !alternate_buffer()) {
        if (Fl::clipboard_contains(Fl::clipboard_plain_text)) {
          Fl::paste(*this, 1, Fl::clipboard_plain_text);
          return 1;
        }
      }

      // In ASCII Strg+A = 1, Strg+B = 2, Strg+C = 3, ...
      if (key >= 'a' && key <= 'z') {
        char ctrl_char = key - 'a' + 1;
        write_pty(&ctrl_char, 1);
        return 1;
      }
      // Catch uppercase letters, if Capslock/Shift is active
      else if (key >= 'A' && key <= 'Z') {
        char ctrl_char = key - 'A' + 1;
        write_pty(&ctrl_char, 1);
        return 1;
      }
    }

    // Arrow keys for command history (up/down) and Cursor navigation
    if (key == FL_Up) {
      write_pty((DECCKM() ? "\033OA" : "\033[A"), 3); // ANSI Escape-Code for Arror up
      redraw_rate(1./30);
      return 1;
    }
    if (key == FL_Down) {
      write_pty((DECCKM() ? "\033OB" : "\033[B"), 3); // ANSI Escape-Code for Arrow down
      redraw_rate(1./30);
      return 1;
    }
    if (key == FL_Right) {
      write_pty((DECCKM() ? "\033OC" :"\033[C"), 3); // ANSI Escape-Code for Arrow right
      redraw_rate(1./30);
      return 1;
    }
    if (key == FL_Left) {
      write_pty((DECCKM() ? "\033OD" : "\033[D"), 3); // ANSI Escape-Code for Arrow left
      redraw_rate(1./30);
      return 1;
    }
    if (key == FL_Delete) {
      write_pty("\033[3~", 4); // ANSI Escape-Code for Delete key
      return 1;
    }
    if (key == FL_Insert) {
      write_pty("\033[2~", 4); // ANSI Escape-Code for Insert key
      return 1;
    }
    if (key == FL_Home) {
      if (state & FL_CTRL) {
        write_pty("\033[1;5H", 6);  // ANSI Escape-Code for Home key
      } else {
        write_pty("\033[H", 3);  // ANSI Escape-Code for Home key
      }
      return 1;
    }
    if (key == FL_End) {
      if (state & FL_CTRL) {
        write_pty("\033[1;5F", 6); // ANSI Escape-Code for End key
      } else {
        write_pty("\033[F", 3); // ANSI Escape-Code for End key
      }
      return 1;
    }
    if (key >= FL_F + 1 && key <= FL_F + 5) {
      char buf[7];
      snprintf(buf, sizeof(buf), "\033[%d~", key - FL_F - 1 + 11);
      write_pty(buf, 5); // ANSI Escape-Code for F1-F5
      return 1;
    }
    if (key >= FL_F + 6 && key <= FL_F + 10) {
      char buf[7];
      snprintf(buf, sizeof(buf), "\033[%d~", key - FL_F - 6 + 17);
      write_pty(buf, 5); // ANSI Escape-Code for F1-F10
      return 1;
    }
    if (key == FL_F + 11) {
      // toggle logging
      log_++;
      log_ %= 3;
      fprintf(logfile_, "logging: %d\n", log_);
      return 1;
    }
    if (key == FL_F + 12) {
      if (state & (FL_CTRL|FL_ALT)) {
         // Ctrl/ALt-F12 switches the standard color palette
         toggle_default_colors();
         return 1;
      }
      // toggle background color
      static std::vector<Fl_Color> bg_colors = {
        0xffffff00, 0x00000000, 0x00007f00, 0x00910000, // white/black/dark blue/dark green
        0x10101000, 0x22222200, 0xdddddd00, 0xf0f0f000  // increasing light gray levels
      };
      static size_t current_bg_index = 0;
      current_bg_index++;
      if (current_bg_index >= bg_colors.size()) {
        current_bg_index = 0;
      }
      color(bg_colors[current_bg_index]);
      return 1;
    }
    if (key == FL_Page_Up) {
      write_pty("\033[5~", 4); // ANSI Escape-Code for Page up
      return 1;
    }
    if (key == FL_Page_Down) {
      write_pty("\033[6~", 4); // ANSI Escape-Code for Page down
      return 1;
    }

    // Handle ALT keys
    if (key >='a' && key <= 'z' && (state & FL_ALT)) {
      char buf[4];
      snprintf(buf, sizeof(buf), "\033%c", key);
      write_pty(buf, 2);
      return 1;
    }

    // Standard textinput (normal chars and Enter)
    const char* text = Fl::event_text();
    int len = Fl::event_length();
    if (len > 0) {
      write_pty(text, len);
      redraw_rate(1./10);
      return 1;
    }
  }
  if (handle_dnd(event)) {
    return 1;
  }

  return Fl_Terminal::handle(event);
}

void Fl_PTY_Terminal::toggle_default_colors() {
  // NOTE: toggling colors during run, will not change current
  //       screen, only new text (that would require FL_Terminal to
  //       store colors 0-15 not as rgb, but as index.
  static bool def = true;
  static Fl_Color def_colrs[32] = { (Fl_Color)-1 };
  static Fl_Color gtk_colrs[32] = {
    // fg normal
    0x17142100, 0xc01c2800, 0x26a26900, 0xa2734c00, 0x12488b00, 0xa347ba00, 0x2aa1b300, 0xd0cfcc00,
    // fg bright
    0x5e5c6400, 0xf6615100, 0x33da7a00, 0xe9ad0c00, 0x2a7bde00, 0xc061cb00, 0x33c7de00, 0xffffff00,
    // bg normal
    0x17142100, 0xc01c2800, 0x26a26900, 0xa2734c00, 0x12488b00, 0xa347ba00, 0x2aa1b300, 0xd0cfcc00,
    // bg bright
    0x5e5c6400, 0xf6615100, 0x33da7a00, 0xe9ad0c00, 0x2a7bde00, 0xc061cb00, 0x33c7de00, 0xffffff00,
  };

  if (def_colrs[0] == (Fl_Color)-1) {
    for (int i = 0; i < 16; i++) {
      def_colrs[i] = xterm_fg_color(i);
      def_colrs[i + 16] = xterm_bg_color(i);
    }
  }
  def = !def;
  Fl_Color *c = def ? def_colrs : gtk_colrs;
  for (int i = 0; i < 16; i++) {
    xterm_fg_color(i, c[i]);
    xterm_bg_color(i, c[i + 16]);
  }
  redraw();
}

// Catch GUI-Resize and pass it on to the Bash
void Fl_PTY_Terminal::resize(int X, int Y, int W, int H) {
  int ow = w();
  int oh = h();
  Fl_Terminal::resize(X, Y, W, H);
  Fl::remove_timeout(resize_cb, this);
  int cols = w_to_col(scrn_.w());
  resize_display_columns(cols);       // change columns to screen width
  default_tabstops();                 // reset tabstops to default 8 char
  set_pty_size();
  if (ow == w() && oh == h()) return;
  Fl::add_timeout(0.1, resize_cb, this);
}

void Fl_PTY_Terminal::resize_post_processing() {
  if (snap_ && !window()->maximize_active()) { // 'snap to character grid' set?
    int W, H;
    int rows = h_to_row(scrn_.h());
    int cols = w_to_col(scrn_.w());
    char_to_pixel_dimension(cols, rows, W, H); // align to character boundaries if on PTY
    if (W != w() || H != h()) {
      // First let the base class change the GUI-Widget size
      Fl_Group::size(W, H);             // IMPORTANT: tell bash the new disp_rows(), disp_cols()!
      do_callback(this, nullptr, (Fl_Callback_Reason)Fl_Terminal::FL_REASON_SIZE_CHANGE);
    }
  }
}

void Fl_PTY_Terminal::set_pty_size() {
  // Only change, when PTY is already active
  if (pty_master_fd_ != -1) {
    // Calculate columns and rows for current size
    int W = w();
    int H = h();
    int columns = display_columns();
    int rows    = display_rows();
    if (log_) {
      fprintf(logfile_, "resized to: %d x %d (%d x %d px)\n", columns, rows, W, H);
    }

    // Prevent invalid values by extreme minimize
    if (columns < 10) {
      columns = 10;
    }
    if (rows < 2) {
      rows = 2;
    }

#ifdef _WIN32
#if HAS_PSEUDO_CONSOLE
    if (_hPC != nullptr) {
      COORD size = { (short)columns, (short)rows };
      // inform Windows ConPTY
      ResizePseudoConsole(_hPC, size);
    }
#endif // HAS_PSEUDO_CONSOLE
#else
    if (pty_master_fd_ >= 0) {
      // Fill OS structure for terminal size
      struct winsize ws;
      ws.ws_col = static_cast<unsigned short>(columns);
      ws.ws_row = static_cast<unsigned short>(rows);
      ws.ws_xpixel = static_cast<unsigned short>(W);
      ws.ws_ypixel = static_cast<unsigned short>(H);

      // Signal to pseudoterminal (and shell) the new size
      ioctl(pty_master_fd_, TIOCSWINSZ, &ws);
    }
#endif
  }
}

void Fl_PTY_Terminal::command(const char *cmd) {
  write_pty(cmd, strlen(cmd));
  write_pty("\n", 1);
}

// --snip--✂----------------Fl_PTY_Terminal.cxx-----------------------------

//
//  FLTK-Term application
//

#include <string>
#include <sstream>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <FL/Fl.H>
#include <FL/Fl_Double_Window.H>
#include <FL/filename.H>
#include <FL/fl_ask.H>

#define APPNAME "fltk_term"
static const int BORDER = 0; // border between window and terminal widget
static int log_ = 0;
static int no_splash = 0;
static FILE *logfile = nullptr;
static int no_set_term = 0;
static int history_lines = -1; // -1: Fl_Terminal default (100)
static int columns = 80;
static int rows = 25;
static Fl_Color color = fl_rgb_color(FL_WHITE);
static int fontsize = 0;
static std::string fontname;
static int alt_colors = 0;
static std::string cmd; // initial command (none)
static std::string splash; // splash screen
static Fl_Preferences prefs(Fl_Preferences::USER_L, APPNAME, APPNAME);

void parse_command_line(int argc, char *argv[]) {
  auto geometry = [&](const std::string &s, int &W, int &H) ->void {
    size_t pos = s.find('x');
    if (pos == std::string::npos) {
      return;
    }
    int w = atoi(s.substr(0, pos).c_str());
    int h = atoi(s.substr(pos + 1).c_str());
    if (w > 10 && w <= 132 && h > 10 && h <= 50) {
      W = w;
      H = h;
    }
  };
  auto get_font =[&](const char *font) ->int {
    fontname = font;
    int fontsize = 0;
    size_t pos;
    if ((pos = fontname.find("::")) != std::string::npos) {
      fontsize = atoi(&fontname.c_str()[pos + 2]);
      fontname.erase(pos);
    }
    return fontsize;
  };
  auto test_arg =[&](const char *arg, char v, int &var) -> bool {
    size_t n = 0;
    if (arg[0] == '-') {
      while (arg[n + 1] == v) {
        var++;
        n++;
      }
    }
    return n;
  };

  for (int i = 1; i < argc; i++) {
    if (argv[i][0] != '-') {
      cmd = argv[i];
    } else {
      if (std::string(argv[i]) == "--help") {
        fprintf(stderr, "Usage:\n"
                "-D ....... dark mode\n"
                "-F name .. use font (optional append ::size)\n"
                "-L name .. log to file\n"
                "-l[l] .... log input [and output]\n"
                "-c ....... use alternate color set (GTK style)\n"
                "-g WxH ... geometry width x height chars\n"
                "-h n ..... use n history lines\n"
                "-s ....... don't show splash screen\n"
                "-t ....... don't set TERM=xterm-256color\n");
        exit(0);
      }
      char o = argv[i][1];
      if (o == 'D') {
        color = 0x10101000; // dark mode
      }
      if (test_arg(argv[i], 'l', log_)) continue;
      if (test_arg(argv[i], 't', no_set_term)) continue;
      if (test_arg(argv[i], 's', no_splash)) continue;
      if (test_arg(argv[i], 'c', alt_colors)) continue;
      if (i + 1 < argc) { // options with parameter
        switch (o) {
          case 'h':
            if (argv[++i][0] >= '0' && argv[i][0] <= '9') {
              history_lines = atoi(argv[i]);
            }
            continue;
          case 'g':
            geometry(argv[++i], columns, rows);
            continue;
          case 'F':
            fontsize = get_font(argv[++i]);
            continue;
          case 'L':
            logfile = fopen(argv[++i], "w");
            continue;
        }
      }
      fprintf(stderr, "Invalid option '%s'\n", argv[i]);
      exit(-1);
    }
  }
} //parse_command_line

const std::string create_splash(Fl_PTY_Terminal &term) {
  std::ostringstream os;
  std::string pad = std::string(std::max((term.display_columns() - 80) / 2, 0), ' ');
  os << "\x1b[?1049h";                    // use alternate buffer
  os << "\x1b[2J\x1b[H\x1b[?25l\x1b[?7l"; // cls+home, cursor off, wrap off
  os << "\n";
  os << "\x1b[34m";
  os << pad << "    ███████╗██╗     ████████╗██╗  ██╗    ████████╗███████╗██████╗ ███╗   ███╗\n";
  os << pad << "    ██╔════╝██║     ╚══██╔══╝██║ ██╔╝    ╚══██╔══╝██╔════╝██╔══██╗████╗ ████║\n";
  os << pad << "    █████╗  ██║        ██║   █████╔╝        ██║   █████╗  ██████╔╝██╔████╔██║\n";
  os << pad << "    ██╔══╝  ██║        ██║   ██╔═██╗        ██║   ██╔══╝  ██╔══██╗██║╚██╔╝██║\n";
  os << pad << "    ██║     ███████╗   ██║   ██║  ██╗       ██║   ███████╗██║  ██║██║ ╚═╝ ██║\n";
  os << pad << "    ╚═╝     ╚══════╝   ╚═╝   ╚═╝  ╚═╝       ╚═╝   ╚══════╝╚═╝  ╚═╝╚═╝     ╚═╝\n";
  os << "\x1b[32m\n";
  os << "\x1b[K\n";
  os << pad << "          ╔═╗    ╔═╗      ╔═══╗╔═══╗╔═══╗╔═══╗                       ╔╗\x1b[K\n";
  os << pad << "         ╔╝╔╝    ╚╗╚╗     ║╔═╗║║╔═╗║║╔═╗║║╔══╝                      ╔╝╚╗\x1b[K\n";
  os << pad << "        ╔╝╔╝ ╔══╗ ╚╗╚╗    ╚╝╔╝║║║ ║║╚╝╔╝║║╚══╗    ╔╗╔╗╔╗╔══╗╔══╗╔╗╔╗╚╗╔╝\x1b[K\n";
  os << pad << "        ║║║  ║╔═╝  ║║║    ╔═╝╔╝║║ ║║╔═╝╔╝║╔═╗║    ║╚╝╚╝║║╔═╝║╔╗║║║║║ ║║\x1b[K\n";
  os << pad << "        ║║║  ║╚═╗  ║║║    ║║╚═╗║╚═╝║║║╚═╗║╚═╝║    ╚╗╔╗╔╝║╚═╗║╚╝║║╚╝║ ║╚╗\x1b[K\n";
  os << pad << "        ╚╗╚╗ ╚══╝ ╔╝╔╝    ╚═══╝╚═══╝╚═══╝╚═══╝     ╚╝╚╝ ╚══╝╚══╝╚══╝ ╚═╝\x1b[K\n";
  os << pad << "         ╚╗╚╗    ╔╝╔╝\x1b[K\n";
  os << pad << "          ╚═╝    ╚═╝\x1b[K\n";
  os << "\x1b[0m";
  os << "\n";
  os << "\n";
  os << pad << "=== 1. System Colors (Indices 0 - 15) ===\n";
  os << pad << "Standard Colors:\n";
  os << pad << "[48;5;0m   0 [0m[48;5;1m   1 [0m[48;5;2m   2 [0m[48;5;3m   3 [0m[48;5;4m   4 [0m[48;5;5m   5 [0m[48;5;6m   6 [0m[48;5;7m   7 [0m\n";
  os << pad << "Bright Colors:\n";
  os << pad << "[48;5;8m   8 [0m[48;5;9m   9 [0m[48;5;10m  10 [0m[48;5;11m  11 [0m[48;5;12m  12 [0m[48;5;13m  13 [0m[48;5;14m  14 [0m[48;5;15m  15 [0m";
  os << "\x1b[0m";
  os << "\x1b[?2026h";  // sync on
  return os.str();
}

class MyTerminal : public Fl_PTY_Terminal {
public:
  MyTerminal(int x, int y, int w, int h, const char *l = 0) : Fl_PTY_Terminal(x, y, w, h, l) {}
  bool alternate_buffer() const { return Fl_Terminal::alternate_buffer(); }
  bool scroll_region_set() const { return Fl_Terminal::scroll_region_set(); }
};

int main(int argc, char** argv) {
  char buf[FL_PATH_MAX];
  prefs.filename(buf, sizeof(buf) - 1);
  std::string prefs_env = "FLTK_TERM_PREFS=" + (std::string)buf;
  fl_putenv(prefs_env.c_str());
  prefs.get("columns", columns, 80);
  prefs.get("rows", rows, 25);
  int c;
  prefs.get("color", c, fl_rgb_color(FL_WHITE));
  color = (Fl_Color)c;
  prefs.get("alt_colors", alt_colors, 0);
  prefs.get("fontname", fontname, "");
  prefs.get("fontsize", fontsize, 0);
  prefs.get("history-lines", history_lines, -1);
  prefs.get("no_splash", no_splash, 0);
  parse_command_line(argc, argv);
#ifdef _WIN32
  Fl::lock();
#else
  setenv("HISTCONTROL", "ignorespace", 1); // don't put splash commands in history
  if (!no_set_term) {
    setenv("TERM", "xterm-256color", 1);
  }
#endif

  // we must create terminal on heap, otherwise FLTK's auto-deleter chokes...
  MyTerminal *terminal = new MyTerminal(0, 0, 100, 100); // create smaller than will be later
  MyTerminal &term = *terminal;
  if (!term.inited()) {
    fprintf(stderr, "Failed to initialize PTY backend\n");
    return 1;
  }
  term.box(FL_FLAT_BOX);
  term.margin(2);
  term.snap(true); // allow 'snap to character grid'
  term.logging(log_, logfile ? logfile : stderr);
  if (fontname.size()) {
    Fl::set_font(FL_COURIER, fontname.c_str());
  }
  term.textsize(fontsize > 0 ? fontsize : 18);
  term.hscrollbar_style(Fl_Terminal::SCROLLBAR_OFF);
  term.scrollbar_size(6);
  if (alt_colors) term.toggle_default_colors(); // switch to GTK colors

  // calculate how the big the window must be for the terminal
  int term_w, term_h;
  term.char_to_pixel_dimension(columns, rows, term_w, term_h);

  // create window in just the right size
  Fl_Double_Window win(term_w + 2 * BORDER, term_h + 2 * BORDER, "FLTK Terminal");
  win.xclass(APPNAME);
  win.add(term); // now add the terminal to it
  win.resizable(term);

  // Send inital terminal size to PTY after window was shown
  term.resize(BORDER, BORDER, term_w, term_h); // resize to full window size
  win.end();
  win.show(/*argc, argv*/);
  win.callback([](Fl_Widget *wgt, void *d) { // window close callback
    // poor mans check, if terminals might run a process currently
    Fl_Window *win  = (Fl_Window *)wgt;
    MyTerminal *term = (MyTerminal *)d;
    // if a terminal application uses the alternate buffer or a scroll region
    // the terminal is definitely not idling currenty...
    if (term->alternate_buffer() || term->scroll_region_set()) {
      fl_message_title(APPNAME);
      fl_alert("There are open processes.\n");
      return; // don't close window
    }
    // close window
    win->hide();
  }, &term);

  ::printf("PTTY %d x %d\n", term.display_columns(), term.display_rows());

  term.callback([](Fl_Widget *wgt, void *d) {
    const char *buf = (const char *)d;
    MyTerminal *term = (MyTerminal *)wgt;
    int reason = Fl::callback_reason();
    switch (reason) {
      case Fl_Terminal::FL_REASON_TITLE_CHANGE: {  // window title has changed
        static std::string window_title;
        if (window_title != buf) {
          window_title = buf;
          term->window()->copy_label(window_title.c_str());
        }
        return;
      }
      case Fl_Terminal::FL_REASON_COLOR_CHANGE:    // background color changed
        term->scrollbar->color(term->color());
        term->window()->color(term->color());
        term->window()->redraw();
        return;
      case Fl_Terminal::FL_REASON_SIZE_CHANGE:     // terminal size changed by reset
        term->window()->size(term->w() + 2 * BORDER, term->h() + 2 * BORDER);
        return;
      case MyTerminal::FL_REASON_PTY_STOPPED: // bash quitted
        term->window()->hide();
        return;
      default:                                     // ANSI command not implemented
        if (log_ && buf && reason >= Fl_Terminal::FL_REASON_NOT_IMPL) {
         fprintf(logfile ? logfile : stderr, "Fl_Terminal NOT IMPLEMENTED (%d): ", reason);
         term->dump(buf, strlen(buf));
        }
    }
  });

  term.color(color); // change color AFTER setting callback
  if (history_lines >= 0) {
    term.history_lines(history_lines);
  }
  if (cmd.empty() && !no_splash) {
    splash = create_splash(term);
  }
  if (cmd.size() || splash.size()) {
    // delay command to let terminal initialize completely before
    Fl::add_timeout(0.2, [](void *d) {
      MyTerminal *term = (MyTerminal *)d;
      cmd.size() ? term->command(cmd.c_str()) : term->append_utf8(splash.c_str());
      if (splash.size()) {
        bool wait = true;
        Fl::add_timeout(3., [](void *d) {
          bool *wait = (bool *)d;
          *wait = false;
        }, &wait);
        while (wait) Fl::check();
        // cleanup after splash      FIXME: how to better regain prompt on all platforms
        term->append_utf8("\033c"); // reset
#ifndef _WIN32
        term->command("clear");     // restore bash prompt
#else
        term->command("\n");        // that works for cmd.exe
#endif
      }
    }, terminal);
  }

  int result = Fl::run();

  // Clean-up
  if (logfile) {
    fclose(logfile);
  }
  prefs.set("columns", terminal->display_columns());
  prefs.set("rows", terminal->display_rows());
  prefs.set("color", (int)terminal->color());
  prefs.set("alt_colors", alt_colors);
  prefs.set("fontname", fontname.c_str());
  prefs.set("fontsize", fontsize);
  prefs.set("history-lines", history_lines);
  prefs.set("no_splash", no_splash);
  delete terminal;
  return result;
}
#else // HAS_PSEUDO_CONSOLE
#include <FL/fl_ask.H>
int main() {
  fl_message_title(APPNAME);
  fl_alert("WIN32 version not supported!\n(need WIN10/6 or higher)");
}
#endif
