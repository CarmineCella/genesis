// system.h -- the Genesis system library: files, text, folders and the process
// (c) by Carmine-Emanuele Cella
//
// Whole files only, no file handles. Every failure is an error message. The part written in
// Genesis is system.gen.

#ifndef GENESIS_SYSTEM_H
#define GENESIS_SYSTEM_H

#include "core.h"
#include <chrono>
#include <ctime>
#include <filesystem>
#include <thread>
#if defined(__unix__) || defined(__APPLE__)  // run starts a program without a shell: POSIX only
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#define GENESIS_RUN
#endif

namespace genesis {
namespace fs = std::filesystem;
inline std::vector<std::string> script_args;  // what args gives: the host sets it
inline bool allow_run = false;                // run is refused until the host sets this
// thrown by exit: the host ends with this status
struct Exit : Stop {
    int code;
    Exit(int c) : Stop("exit"), code(c) {}
};
inline Val strings(const std::vector<std::string>& v) {  // a list of strings
    List r;
    for (auto& s : v) r.push_back(Val{s});
    return mk(std::move(r));
}

// ------------------------------------------------------------- whole files
// a file name: not empty, and without a zero byte, which would cut it short
inline const std::string& pathname(const Val& x) {
    if (str(x).empty() || str(x).find('\0') != std::string::npos) {
        fail("invalid file name: " + show(x));
    }
    return str(x);
}
// the system's reason for a failure, as an error
inline void check(const std::error_code& ec, const char* what, const std::string& name) {
    if (ec) fail(std::string("cannot ") + what + " " + name + ": " + ec.message());
}
// all the bytes of an open file. Not sized first: a device has no size, and may have no end
inline std::string contents(std::ifstream& in, const std::string& name) {
    // a folder opens: reading it fails under Linux, and looks like an empty file under macOS
    if (!in || (in.peek(), in.bad()) || fs::is_directory(name)) fail("cannot open " + name);
    in.clear();
    std::string s;
    std::vector<char> block(1 << 16);
    while (in.read(block.data(), std::streamsize(block.size())), in.gcount() > 0) {
        if (s.size() + size_t(in.gcount()) > LIMIT) fail("file too large: " + name);
        s.append(block.data(), size_t(in.gcount()));
    }
    if (in.bad()) fail("cannot read " + name);
    return s;
}
inline std::string contents(const Val& x) {  // all the bytes of the file named x
    std::ifstream in(pathname(x), std::ios::binary);
    return contents(in, str(x));
}
// the bytes s as the file named x; gives x
inline Val store(const Val& x, const std::string& s, std::ios::openmode mode = std::ios::trunc) {
    std::ofstream out(pathname(x), std::ios::binary | mode);
    out.write(s.data(), std::streamsize(s.size()));
    out.close();
    if (!out) fail("cannot write " + str(x));
    return x;
}
// x as the text that parse reads back exactly: as print, but with every element of an array,
// each in the shortest form that gives the same number
inline void repr(const Val& x, std::ostream& o) {
    Guard g;
    if (is<Prim>(x)) fail("a primitive has no written form: " + show(x));
    if (is<Ptr>(x) && !lst(x).empty()) {
        o << '(';
        for (size_t i = 0; i < lst(x).size(); i++) {
            if (i) o << ' ';
            repr(lst(x)[i], o);
        }
        o << ')';
    } else if (is<Num>(x)) {
        const Array& v = arr(x);
        if (v.size() != 1) o << '[';
        for (size_t i = 0; i < v.size(); i++) {
            char b[32];
            if (i) o << ' ';
            if (v[i] != v[i]) o << "nan";
            else o.write(b, std::to_chars(b, b + 32, v[i]).ptr - b);
        }
        if (v.size() != 1) o << ']';
    } else {
        print(x, o);  // nil, a string, a symbol
    }
}
inline std::string repr(const Val& x) {
    std::ostringstream o;
    repr(x, o);
    return o.str();
}
// the one value written in s, not evaluated; where: the name of s for an error
inline Val parse(const std::string& s, const std::string& where) {
    std::istringstream in(s);
    std::string t = next(in);
    if (t.empty()) fail("no value in " + where);
    Val v = read(in, t, true);
    if (!next(in).empty()) fail("more than one value in " + where);
    return v;
}
inline Val read_text(List& a, Frame&) {  // (read-text path)
    return Val{contents(a[0])};
}
inline Val write_text(List& a, Frame&) {  // (write-text path s)
    return store(a[0], str(a[1]));
}
inline Val append_text(List& a, Frame&) {  // (append-text path s)
    return store(a[0], str(a[1]), std::ios::app);
}
inline Val read_file(List& a, Frame&) {  // (read-file path): the one value in the file
    return parse(contents(a[0]), str(a[0]));
}
inline Val write_file(List& a, Frame&) {  // (write-file path x): what read-file reads back
    return store(a[0], repr(a[1]) + "\n");
}
inline Val read_raw(List& a, Frame&) {  // (read-raw path): each byte is one number
    std::string s = contents(a[0]);
    Array r(s.size());
    for (size_t i = 0; i < s.size(); i++) r[i] = double(static_cast<unsigned char>(s[i]));
    return vec(std::move(r));
}
inline Val write_raw(List& a, Frame&) {  // (write-raw path x): each number of x is one byte
    std::string s;
    for (double d : arr(a[1])) {
        if (!(d >= 0 && d <= 255 && std::floor(d) == d)) {
            fail("a byte is a whole number from 0 to 255, got " + show(num(d)));
        }
        s += char(d);
    }
    return store(a[0], s);
}

// -------------------------------------------------------------------- load
// the files being loaded on this thread, the innermost last, each as the path that was opened
inline thread_local std::vector<std::string> loading;
// one per load: its file is in that list for as long as the load lasts, however it ends
struct Loading {
    Loading(const std::string& path) { loading.push_back(path); }
    ~Loading() { loading.pop_back(); }
};
// a file of code to read, and the path where it was found: as it is named, then beside the
// file that is loading it, then in ~/.genesis. A file that is being loaded is refused
inline std::ifstream source(const std::string& name, std::string& path) {
    std::vector<fs::path> places{name};
    if (!loading.empty() && fs::path(name).is_relative()) {
        places.push_back(fs::path(loading.back()).parent_path() / name);
    }
    if (getenv("HOME")) places.push_back(fs::path(getenv("HOME")) / ".genesis" / name);
    for (auto& place : places) {
        std::ifstream in(place);
        if (!in || (in.peek(), in.bad()) || fs::is_directory(place)) continue;  // a folder opens, but cannot be read
        in.clear();
        std::error_code ec;
        fs::path whole = fs::canonical(place, ec);  // one spelling, however the file was reached
        path = ec ? place.string() : whole.string();
        if (std::count(loading.begin(), loading.end(), path)) {
            fail(name + " is already being loaded");
        }
        return in;
    }
    fail("cannot open " + name);
}
// read and evaluate every statement of a file in env; the last value
inline Val load(const std::string& name, Frame& env) {
    Guard guard;
    std::string path;
    std::ifstream in = source(name, path);
    Loading here(path);
    fun = nullptr;  // the file's own errors do not carry the names of the caller
    prim = nullptr;
    Val v;
    std::streamoff at = 0;  // where the current form starts, for the line number of an error
    try {
        for (std::string t; !(t = next(in)).empty();) {
            at = in.tellg();
            v = eval(statement(in, t, true), &env);
        }
    } catch (Return& r) {  // a return at the top level of the file ends the file
        return r.v;
    } catch (Stop&) {  // a stop from the host, or an exit, goes up as it is
        throw;
    } catch (std::exception& e) {  // the reader keeps no line count: count the lines before
        in.clear();
        in.seekg(0);
        int line = 1;
        for (char c; (at < 0 || at-- > 0) && in.get(c);) line += c == '\n';
        throw std::runtime_error(name + ":" + std::to_string(line) + ": " + e.what());
    }
    return v;
}
inline Val load_file(List& a, Frame& e) {  // (load path)
    return load(str(a[0]), e);
}

// -------------------------------------------------------------------- text
// (split s sep?): the pieces of s between separators; with no separator, its words
inline Val split(List& a, Frame&) {
    const std::string& s = str(a[0]);
    const size_t none = std::string::npos;
    List r;
    if (a.size() == 1) {
        for (size_t i = 0, j; (i = s.find_first_not_of(" \t\r\n", i)) != none; i = j) {
            j = std::min(s.find_first_of(" \t\r\n", i), s.size());
            r.push_back(Val{s.substr(i, j - i)});
        }
        return mk(std::move(r));
    }
    if (str(a[1]).empty()) fail("the separator is empty");
    for (size_t i = 0, j = 0; j != none; i = j + str(a[1]).size()) {
        j = s.find(str(a[1]), i);
        r.push_back(Val{s.substr(i, j == none ? none : j - i)});
    }
    return mk(std::move(r));
}
// (numbers s): the numbers written in s, between spaces, commas or semicolons. They are read
// as the reader of the language reads them, whatever the locale of the host
inline Val numbers(List& a, Frame&) {
    const std::string& s = str(a[0]);
    const size_t none = std::string::npos;
    const char* between = " \t\r\n,;";
    std::vector<double> v;
    std::istringstream in;
    in.imbue(std::locale::classic());
    for (size_t i = 0, j; (i = s.find_first_not_of(between, i)) != none; i = j) {
        j = std::min(s.find_first_of(between, i), s.size());
        std::string t = s.substr(i, j - i);
        double d = t == "nan" ? NAN : t == "inf" ? INFINITY : -INFINITY;
        if (t != "nan" && t != "inf" && t != "-inf") {
            in.clear();
            in.str(t);
            bool digits = t.find_first_not_of("0123456789+-.eE") == none;
            if (!digits || !(in >> d) || in.peek() != EOF) fail("not a number: " + t);
        }
        if (v.size() == LIMIT) fail("too many numbers");
        v.push_back(d);
    }
    return vec(Array(v.data(), v.size()));
}
// (input prompt?): a line from the standard input, without its end; nil when the input ended
inline Val input(List& a, Frame&) {
    if (!a.empty()) std::cout << str(a[0]) << std::flush;
    std::string s;
    int c = std::cin.get();
    if (c == EOF) return Val{};
    for (; c != EOF && c != '\n'; c = std::cin.get()) {
        if (s.size() == LIMIT) fail("line too long");
        s += char(c);
    }
    if (!s.empty() && s.back() == '\r') s.pop_back();
    return Val{s};
}
inline Val repr_text(List& a, Frame&) {  // (repr x)
    return Val{repr(a[0])};
}
inline Val parse_text(List& a, Frame&) {  // (parse s)
    return parse(str(a[0]), "the string");
}

// ----------------------------------------------------------------- folders
inline Val list_dir(List& a, Frame&) {  // (list-dir path?): the names in a folder, sorted
    std::string name = a.empty() ? "." : pathname(a[0]);
    std::error_code ec;
    std::vector<std::string> names;
    for (fs::directory_iterator it(name, ec), end; !ec && it != end; it.increment(ec)) {
        names.push_back(it->path().filename().string());
    }
    check(ec, "list", name);
    std::sort(names.begin(), names.end());
    return strings(names);
}
inline Val is_file(List& a, Frame&) {  // (file? path): there, and not a folder
    std::error_code ec;
    return num(fs::exists(pathname(a[0]), ec) && !fs::is_directory(str(a[0]), ec));
}
inline Val is_dir(List& a, Frame&) {  // (dir? path)
    std::error_code ec;
    return num(fs::is_directory(pathname(a[0]), ec));
}
inline Val make_dir(List& a, Frame&) {  // (make-dir path): with the folders above it
    std::error_code ec;
    fs::create_directories(pathname(a[0]), ec);
    check(ec, "make", str(a[0]));
    return a[0];
}
inline Val remove(List& a, Frame&) {  // (remove path): one file, or one empty folder
    std::error_code ec;
    if (!fs::remove(pathname(a[0]), ec) && !ec) {
        fail("cannot remove " + str(a[0]) + ": there is no such file");
    }
    check(ec, "remove", str(a[0]));
    return a[0];
}
inline Val rename(List& a, Frame&) {  // (rename from to): never onto something that is there
    std::error_code ec;
    if (fs::exists(fs::symlink_status(pathname(a[1]), ec))) {
        fail("cannot rename to " + str(a[1]) + ": it is there already");
    }
    fs::rename(pathname(a[0]), str(a[1]), ec);
    check(ec, "rename", str(a[0]));
    return a[1];
}
inline Val copy_file(List& a, Frame&) {  // (copy-file from to): never onto something there
    std::error_code ec;
    bool copied = fs::copy_file(pathname(a[0]), pathname(a[1]), ec);
    if (!copied && !ec) ec = std::make_error_code(std::errc::file_exists);
    check(ec, "copy", str(a[0]));
    return a[1];
}
inline Val cwd(List&, Frame&) {  // (cwd)
    std::error_code ec;
    std::string s = fs::current_path(ec).string();
    check(ec, "find", "the current folder");
    return Val{s};
}
inline Val cd(List& a, Frame&) {  // (cd path)
    std::error_code ec;
    fs::current_path(pathname(a[0]), ec);
    check(ec, "go to", str(a[0]));
    return a[0];
}
inline Val file_size(List& a, Frame&) {  // (file-size path)
    std::error_code ec;
    auto n = fs::file_size(pathname(a[0]), ec);
    check(ec, "measure", str(a[0]));
    return num(double(n));
}
// (file-time path): when it was last written, as time counts, to a millisecond
inline Val file_time(List& a, Frame&) {
    std::error_code ec;
    auto t = fs::last_write_time(pathname(a[0]), ec);
    check(ec, "date", str(a[0]));
    // the clock of the files has its own start: go through the difference from now
    auto since = t - fs::file_time_type::clock::now() + std::chrono::system_clock::now();
    double seconds = std::chrono::duration<double>(since.time_since_epoch()).count();
    return num(std::round(seconds * 1000) / 1000);
}

// ----------------------------------------------------------------- process
template <class Clock> Val now(List&, Frame&) {  // (clock), (time): the seconds of a clock
    return num(std::chrono::duration<double>(Clock::now().time_since_epoch()).count());
}
inline Val arguments(List&, Frame&) {  // (args)
    return strings(script_args);
}
inline Val environment(List& a, Frame&) {  // (getenv name): a string, or nil
    const char* v = std::getenv(str(a[0]).c_str());
    return v ? Val{std::string(v)} : Val{};
}
// (date time?): "2026-11-25 23:31:07", local time; now, or at the given time
inline Val date(List& a, Frame& e) {
    double s = scalar(a.empty() ? now<std::chrono::system_clock>(a, e) : a[0]);
    if (!(std::fabs(s) < 1e11)) fail("invalid time: " + show(a[0]));
    std::time_t t = std::time_t(std::floor(s));
    std::tm tm{};
#ifdef _WIN32
    bool ok = !localtime_s(&tm, &t);
#else
    bool ok = localtime_r(&t, &tm);
#endif
    char b[32];
    if (!ok || !std::strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &tm)) {
        fail("invalid time: " + show(num(s)));
    }
    return Val{std::string(b)};
}
inline Val sleep(List& a, Frame&) {  // (sleep seconds): in short naps, so the host can stop it
    using Clock = std::chrono::steady_clock;
    double s = scalar(a[0]);
    if (!(s >= 0 && s < 1e9)) fail("expected a time in seconds, 0 or more, got " + show(a[0]));
    auto end = Clock::now();
    end += std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(s));
    for (auto t = Clock::now(); t < end; t = Clock::now()) {
        if (hook && hook()) throw Stop("interrupted");
        auto nap = std::min<Clock::duration>(end - t, std::chrono::milliseconds(50));
        std::this_thread::sleep_for(nap);
    }
    return Val{};
}
// (exit code?): unwinds to the host, which ends with the code; a host that embeds Genesis
// lives on
inline Val quit(List& a, Frame&) {
    double c = a.empty() ? 0 : scalar(a[0]);
    if (!(c >= 0 && c <= 255 && std::floor(c) == c)) {
        fail("the code is a whole number from 0 to 255, got " + show(a[0]));
    }
    throw Exit(int(c));
}
// (run program arguments?): no shell reads the words; gives (status output). The program
// writes its output and its errors in a pipe, and reads nothing
inline Val start(List& a, Frame&) {
#ifdef GENESIS_RUN
    if (!allow_run) fail("not allowed: the host must turn it on (genesis -x)");
    std::vector<std::string> words{pathname(a[0])};
    if (a.size() > 1) {
        for (auto& x : lst(a[1])) {
            if (str(x).find('\0') != std::string::npos) fail("invalid argument: " + show(x));
            words.push_back(str(x));
        }
    }
    std::vector<char*> argv;
    for (auto& w : words) argv.push_back(w.data());
    argv.push_back(nullptr);
    int fd[2];
    if (::pipe(fd)) fail("cannot run " + words[0] + ": no pipe");
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
    posix_spawn_file_actions_adddup2(&fa, fd[1], 2);
    posix_spawn_file_actions_addclose(&fa, fd[0]);
    posix_spawn_file_actions_addclose(&fa, fd[1]);
    pid_t pid;
    int err = posix_spawnp(&pid, argv[0], &fa, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    ::close(fd[1]);
    if (err) {
        ::close(fd[0]);
        fail("cannot run " + words[0] + ": " + std::strerror(err));
    }
    std::string out;
    std::vector<char> block(1 << 16);
    bool full = false;  // more output than a string may hold: the program is stopped
    for (ssize_t n; !full && (n = ::read(fd[0], block.data(), block.size())) != 0;) {
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) break;
        full = out.size() + size_t(n) > LIMIT;
        if (full) ::kill(pid, SIGKILL);
        else out.append(block.data(), size_t(n));
    }
    ::close(fd[0]);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (full) fail("too much output from " + words[0]);
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    return mk(List{num(code), Val{out}});
#else
    (void)a;
    fail("not available on this system");
#endif
}

// the table, written as in core.h: a comment that starts with three slashes is the manual's
// text for the entry of its line, and goes on in such comments on the lines below
inline const Prim system_prims[] = {
    Prim{"read-text", "path", read_text},    /// [Files] The whole file as a string.
    Prim{"write-text", "path s", write_text},  /// Makes the file hold the string `s`, replacing
                                               /// what it held; gives `path`.
    Prim{"append-text", "path s", append_text},  /// Adds the string `s` at the end of the file;
                                                 /// gives `path`.
    Prim{"read-file", "path", read_file},    /// The value written in a file, not evaluated. The
                                             /// file holds exactly one value: what `write-file`
                                             /// wrote.
    Prim{"write-file", "path x", write_file},  /// Writes the value `x` to a file, exactly, so that
                                               /// `read-file` gives back a value equal to `x`;
                                               /// gives `path`.
    Prim{"read-raw", "path", read_raw},      /// The bytes of a file, as an array of numbers from 0
                                             /// to 255.
    Prim{"write-raw", "path x", write_raw},  /// Writes each number of the array `x`, from 0 to 255,
                                             /// as one byte; gives `path`.
    Prim{"load", "path", load_file},         /// Runs a file of code in the place where it is
                                             /// called; the value of its last form. The file is
                                             /// looked for as it is named, then beside the file
                                             /// that holds the `load`, then in `~/.genesis`. A
                                             /// file that is being loaded cannot be loaded again
                                             /// from inside itself. Only `load` searches: every
                                             /// other function takes a path as it is, from the
                                             /// current folder.
    Prim{"split", "s sep?", split},          /// [Text] The pieces of `s` between the separators
                                             /// `sep`, as a list of strings; with no `sep`, the
                                             /// words of `s`.
    Prim{"numbers", "s", numbers},           /// The numbers written in `s`, between spaces, commas
                                             /// or semicolons, as an array; anything else in `s`
                                             /// is an error.
    Prim{"repr", "x", repr_text},            /// The value as a string that `parse` reads back
                                             /// exactly: every element of an array, with all its
                                             /// digits.
    Prim{"parse", "s", parse_text},          /// The one value written in the string `s`, not
                                             /// evaluated.
    Prim{"input", "prompt?", input},         /// Prints `prompt`, then gives the next line of the
                                             /// standard input as a string, or `nil` when the
                                             /// input has ended.
    Prim{"list-dir", "path?", list_dir},     /// [Folders] The names of what is in a folder (the
                                             /// current one if none is given), sorted, as a list
                                             /// of strings.
    Prim{"file?", "path", is_file},          /// 1 if `path` is there and is not a folder, else 0.
    Prim{"dir?", "path", is_dir},            /// 1 if `path` is a folder, else 0.
    Prim{"make-dir", "path", make_dir},      /// Makes a folder, and the folders above it that are
                                             /// missing; gives `path`.
    Prim{"remove", "path", remove},          /// Removes one file or one empty folder; a folder that
                                             /// is not empty is an error.
    Prim{"rename", "from to", rename},       /// Renames or moves a file or a folder; an error if
                                             /// `to` is there already. Gives `to`.
    Prim{"copy-file", "from to", copy_file},  /// Copies a file; an error if `to` is there already.
                                              /// Gives `to`.
    Prim{"file-size", "path", file_size},    /// The size of a file in bytes.
    Prim{"file-time", "path", file_time},    /// When a file was last written, in seconds as `time`
                                             /// counts them.
    Prim{"cwd", "", cwd},                    /// The current folder.
    Prim{"cd", "path", cd},                  /// Makes `path` the current folder, for the whole
                                             /// program; gives `path`.
    Prim{"args", "", arguments},             /// [Process] The words that follow `--` on the command
                                             /// line, as a list of strings.
    Prim{"getenv", "name", environment},     /// The value of a variable of the environment, as a
                                             /// string, or `nil` if it is not set.
    Prim{"exit", "code?", quit},             /// Ends the program with the status `code` (0 if none
                                             /// is given), from 0 to 255.
    Prim{"clock", "", now<std::chrono::steady_clock>},  /// Seconds on a clock that never goes back:
                                                        /// the difference of two readings is the
                                                        /// time between them.
    Prim{"time", "", now<std::chrono::system_clock>},  /// The seconds since the start of 1970.
    Prim{"date", "time?", date},             /// The local date and hour of `time` (now, if none is
                                             /// given), as the string `"2026-11-25 23:31:07"`.
    Prim{"sleep", "seconds", sleep},         /// Waits; `nil`.
    Prim{"run", "program arguments?", start},  /// Runs a program with a list of strings as its
                                               /// arguments, and waits for it: the list of its
                                               /// status and of what it printed. No shell reads
                                               /// the words. Refused unless Genesis was started
                                               /// with `-x`; not available on Windows.
};
}
#endif // GENESIS_SYSTEM_H

// eof
