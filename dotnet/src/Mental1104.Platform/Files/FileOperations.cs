using System.ComponentModel;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;

[assembly: InternalsVisibleTo("Mental1104.Tests")]

namespace Mental1104.Files;

/// <summary>提供文件、目录与符号链接移动，不合并目录、不跟随链接；无共享可变状态。</summary>
public static class FileOperations
{
    /// <summary>Linux statx 的稳定 ABI 快照；只读取内核已初始化的基本字段。</summary>
    [StructLayout(LayoutKind.Explicit, Size = 256)]
    internal struct Snapshot
    {
        [FieldOffset(0)] internal uint Mask;
        [FieldOffset(28)] internal ushort Mode;
        [FieldOffset(32)] internal ulong Inode;
        [FieldOffset(40)] internal ulong Size;
        [FieldOffset(96)] internal long ChangeSeconds;
        [FieldOffset(104)] internal uint ChangeNanos;
        [FieldOffset(112)] internal long ModifiedSeconds;
        [FieldOffset(120)] internal uint ModifiedNanos;
        [FieldOffset(136)] internal uint DeviceMajor;
        [FieldOffset(140)] internal uint DeviceMinor;
        internal readonly bool Directory => (Mode & 0xf000) == 0x4000;
        internal readonly bool Link => (Mode & 0xf000) == 0xa000;
        internal readonly bool Regular => (Mode & 0xf000) == 0x8000;
    }

    /// <summary>源路径与复制前元信息，清单后序删除以免误删未知新增项。</summary>
    /// <param name="Path">源绝对路径。</param><param name="Info">不跟随链接的原快照。</param>
    private sealed record Entry(string Path, Snapshot Info);

    /// <summary>每次调用的真实 I/O 边界；测试可替换操作而不改变进程全局状态。</summary>
    internal class MoveIo
    {
        /// <summary>原子移动 source 到 target，overwrite 交由内核裁决；失败抛 IOException。</summary>
        internal virtual void Rename(string source, string target, bool overwrite)
        {
            if (OperatingSystem.IsWindows())
            {
                if (!MoveFileEx(source, target, overwrite ? 1u : 0u)) throw NativeError("atomic rename failed");
                return;
            }
            int rc = overwrite ? RenamePosix(source, target) : RenameNoReplace(-100, source, -100, target, 1);
            if (rc != 0) throw NativeError("atomic rename failed");
        }

        /// <summary>POSIX 同步 path 目录，失败抛 IOException；Windows 跳过不支持的目录同步，不承诺断电持久化。</summary>
        internal virtual void SyncDirectory(string path)
        {
            if (OperatingSystem.IsWindows()) return;
            int fd = Open(path, 0x10000 | 0x80000, 0);
            if (fd < 0) throw NativeError("open directory failed");
            using var handle = new SafeFileHandle((IntPtr)fd, true);
            if (Fsync(fd) != 0) throw NativeError("directory sync failed");
        }

        /// <summary>删除 path 的一项；directory 表示真实目录，绝不递归跟随链接。</summary>
        internal virtual void Remove(string path, bool directory)
        {
            if (directory) Directory.Delete(path); else File.Delete(path);
        }

        /// <summary>将 input 分块复制到 output，核验 expected 长度并逐字节读回。</summary>
        internal virtual void Copy(FileStream input, FileStream output, ulong expected)
        {
            byte[] a = new byte[65536], b = new byte[65536];
            ulong count = 0;
            int n;
            while ((n = input.Read(a)) != 0) { output.Write(a, 0, n); count += (uint)n; }
            if (count != expected) throw new IOException("copy size verification failed");
            output.Flush();
            input.Position = output.Position = 0;
            while ((n = ReadBlock(input, a)) != 0)
            {
                int m = ReadBlock(output, b);
                if (n != m || !a.AsSpan(0, n).SequenceEqual(b.AsSpan(0, m)))
                    throw new IOException("copy readback verification failed");
            }
            if (output.ReadByte() != -1) throw new IOException("copy length changed");
        }
    }

    /// <summary>读取 stream 至 buffer 满或 EOF，返回实际字节数；流归调用方所有。</summary>
    private static int ReadBlock(Stream stream, byte[] buffer)
    {
        int count = 0;
        while (count < buffer.Length)
        {
            int n = stream.Read(buffer, count, buffer.Length - count);
            if (n == 0) break;
            count += n;
        }
        return count;
    }

    /// <summary>从 errno 构建 IOException；operation 为 ASCII 上下文，内部原因保留数值错误码。</summary>
    private static IOException NativeError(string operation)
    {
        int code = Marshal.GetLastPInvokeError();
        return new IOException($"{operation} (errno {code})", new Win32Exception(code));
    }

    /// <summary>取得 path 的 statx 基本快照；fd 非负时改为检查该已打开文件。</summary>
    private static Snapshot Stat(string path, int fd = -1)
    {
        if (Statx(fd < 0 ? -100 : fd, fd < 0 ? path : "", fd < 0 ? 0x100 : 0x1000, 0x7ff, out Snapshot info) != 0)
            throw NativeError("stat source failed");
        if ((info.Mask & 0x7c3) != 0x7c3) throw new IOException("required source metadata unavailable");
        return info;
    }

    /// <summary>比较 a/b 的设备、inode 和模式，返回身份是否一致。</summary>
    private static bool Same(Snapshot a, Snapshot b) => a.Inode == b.Inode && a.DeviceMajor == b.DeviceMajor && a.DeviceMinor == b.DeviceMinor && a.Mode == b.Mode;

    /// <summary>复核 entry；identityOnly 用于全树复核后的清理，忽略自身清理造成的时间变化，冲突抛 IOException。</summary>
    private static void Verify(Entry entry, bool identityOnly = false)
    {
        Snapshot now = Stat(entry.Path);
        if (!Same(entry.Info, now) || (!identityOnly && (entry.Info.Size != now.Size || entry.Info.ModifiedSeconds != now.ModifiedSeconds || entry.Info.ModifiedNanos != now.ModifiedNanos || entry.Info.ChangeSeconds != now.ChangeSeconds || entry.Info.ChangeNanos != now.ChangeNanos)))
            throw new IOException("source changed during move");
    }

    /// <summary>将 info 的 mtime 恢复到 target 本身，link 控制不跟随链接；失败抛 IOException。</summary>
    private static void RestoreTime(string target, Snapshot info, bool link)
    {
        var time = new Timespec { Seconds = info.ModifiedSeconds, Nanos = info.ModifiedNanos };
        if (Utimens(-100, target, new[] { time, time }, link ? 0x100 : 0) != 0) throw NativeError("restore modification time failed");
    }

    /// <summary>递归复制 source 到私有 target，entries 追加快照，io 为本次 I/O 边界。</summary>
    private static void CopyTree(string source, string target, List<Entry> entries, MoveIo io)
    {
        if (!OperatingSystem.IsLinux()) throw new PlatformNotSupportedException("copy requires Linux");
        Snapshot info = Stat(source);
        var entry = new Entry(source, info);
        entries.Add(entry);
        if (info.Link)
        {
            string text = new FileInfo(source).LinkTarget ?? throw new IOException("cannot read symbolic link");
            File.CreateSymbolicLink(target, text);
            RestoreTime(target, info, true);
        }
        else if (info.Directory)
        {
            if (Mkdir(target, 0x1c0) != 0) throw NativeError("create temporary directory failed");
            foreach (string child in Directory.EnumerateFileSystemEntries(source).OrderBy(p => p, StringComparer.Ordinal))
                CopyTree(child, Path.Combine(target, Path.GetFileName(child)), entries, io);
            File.SetUnixFileMode(target, (UnixFileMode)(info.Mode & 0x1ff));
            RestoreTime(target, info, false);
            io.SyncDirectory(target);
        }
        else if (info.Regular)
        {
            // O_NOFOLLOW/O_NONBLOCK 防止最后一级替换成链接或 FIFO 后阻塞；祖先目录须由调用方独占。
            int fd = Open(source, 0x20000 | 0x80000 | 0x800, 0);
            if (fd < 0) throw NativeError("open source failed");
            using var handle = new SafeFileHandle((IntPtr)fd, true);
            if (!Same(info, Stat("", fd))) throw new IOException("source replaced before copy");
            using var input = new FileStream(handle, FileAccess.Read);
            using var output = new FileStream(target, new FileStreamOptions { Mode = FileMode.CreateNew, Access = FileAccess.ReadWrite, Share = FileShare.None, UnixCreateMode = UnixFileMode.UserRead | UnixFileMode.UserWrite });
            io.Copy(input, output, info.Size);
            File.SetUnixFileMode(target, (UnixFileMode)(info.Mode & 0x1ff));
            RestoreTime(target, info, false);
            output.Flush(true);
        }
        else throw new IOException("unsupported source type");
        Verify(entry);
    }

    /// <summary>取得 path 的父目录；传入绝对路径，返回非空目录。</summary>
    private static string Parent(string path) => Path.GetDirectoryName(path) ?? throw new IOException("invalid move path");

    /// <summary>识别需要补充移动阶段信息的普通 I/O 故障，error 不含编程错误。</summary>
    private static bool IoFailure(Exception error) => error is IOException or UnauthorizedAccessException;

    /// <summary>平台无关的目录项身份；只用于移动检查，复制快照仍保留各自原生 ABI。</summary>
    /// <param name="Volume">卷或设备身份。</param><param name="Index">卷内文件身份。</param>
    /// <param name="Directory">是否为真实目录，不包含目录链接。</param><param name="Supported">是否属于允许移动的类型。</param>
    private readonly record struct FileIdentity(ulong Volume, ulong Index, bool Directory, bool Supported);

    /// <summary>读取 path 的本机身份；缺失返回 null，查询错误抛异常，不以 File.Exists 隐藏权限错误。</summary>
    private static FileIdentity? FindIdentity(string path)
    {
        try
        {
            if (OperatingSystem.IsWindows())
            {
                WindowsInfo info = WindowsStat(path);
                return new(info.Volume, ((ulong)info.IndexHigh << 32) | info.IndexLow,
                    (info.Attributes & 0x410) == 0x10, true);
            }
            Snapshot snapshot = Stat(path);
            return new(((ulong)snapshot.DeviceMajor << 32) | snapshot.DeviceMinor,
                snapshot.Inode, snapshot.Directory, snapshot.Regular || snapshot.Directory || snapshot.Link);
        }
        catch (IOException error) when (error.InnerException is Win32Exception native &&
            (native.NativeErrorCode == 2 || (OperatingSystem.IsWindows() && native.NativeErrorCode == 3)))
        { return null; }
    }

    /// <summary>拒绝将 info 代表的目录移动到 target 的后代；Windows 由原子命名执行该检查。</summary>
    private static void RejectDescendant(FileIdentity info, string target)
    {
        if (!info.Directory || OperatingSystem.IsWindows()) return;
        string? cursor = Parent(target);
        while (cursor is not null)
        {
            string resolved = Resolve(cursor);
            if (FindIdentity(resolved) is FileIdentity ancestor && info.Volume == ancestor.Volume && info.Index == ancestor.Index)
                throw new IOException("target is inside source");
            cursor = Path.GetDirectoryName(resolved);
        }
    }

    /// <summary>执行共用的 source 到 target 移动，overwrite 控制替换，io 提供本机命名及同步；失败抛异常。</summary>
    internal static void MoveWith(string source, string target, bool overwrite, MoveIo io)
    {
        if (!OperatingSystem.IsWindows() && (!OperatingSystem.IsLinux() || RuntimeInformation.ProcessArchitecture is not (Architecture.X64 or Architecture.Arm64)))
            throw new PlatformNotSupportedException("move requires Windows or Linux x64/arm64");
        string src = Path.GetFullPath(source), dst = Path.GetFullPath(target);
        FileIdentity info = FindIdentity(src) ?? throw new FileNotFoundException("move source not found", src);
        if (!info.Supported) throw new IOException("unsupported source type");
        if (FindIdentity(dst) is FileIdentity other && info.Volume == other.Volume && info.Index == other.Index)
            throw new IOException("source and target are aliases");
        RejectDescendant(info, dst);
        try { io.Rename(src, dst, overwrite); }
        catch (IOException error) when (error.InnerException is Win32Exception native &&
            native.NativeErrorCode == (OperatingSystem.IsWindows() ? 17 : 18))
        { CrossMove(src, dst, overwrite, io); return; }
        // 两个平台共同核验源已移除，防止覆盖硬链接竞争被误判为完成。
        Exception? sourceError = null;
        try { if (FindIdentity(src) is not null) sourceError = new IOException("source remains after rename"); }
        catch (Exception error) when (IoFailure(error)) { sourceError = error; }
        try { io.SyncDirectory(Parent(dst)); io.SyncDirectory(Parent(src)); }
        catch (Exception error) when (IoFailure(error)) { throw new IOException($"rename completed; directory sync failed: {src} -> {dst}", error); }
        if (sourceError is not null) throw new IOException($"rename completed; source remains or cannot be checked: {src}", sourceError);
    }

    /// <summary>解析 path 的真实路径，返回新字符串并释放 libc 缓冲区；失败抛 IOException。</summary>
    private static string Resolve(string path)
    {
        IntPtr value = Realpath(path, IntPtr.Zero);
        if (value == IntPtr.Zero) throw NativeError("resolve parent failed");
        try { return Marshal.PtrToStringUTF8(value) ?? throw new IOException("resolve parent failed"); }
        finally { Free(value); }
    }

    /// <summary>跨卷复制 src 到 dst；overwrite 控制原子发布，io 保留 I/O 阶段边界。</summary>
    private static void CrossMove(string src, string dst, bool overwrite, MoveIo io)
    {
        if (OperatingSystem.IsWindows()) throw new IOException($"cross-volume move unsupported on Windows: {src} -> {dst}");
        string stage;
        while (true)
        {
            stage = Path.Combine(Parent(dst), ".move-" + Guid.NewGuid().ToString("N"));
            if (Mkdir(stage, 0x1c0) == 0) break;
            if (Marshal.GetLastPInvokeError() != 17) throw NativeError("create private staging directory failed");
        }
        try
        {
            string payload = Path.Combine(stage, "payload");
            var entries = new List<Entry>();
            CopyTree(src, payload, entries, io);
            foreach (Entry entry in entries) Verify(entry);
            io.SyncDirectory(stage);
            io.SyncDirectory(Parent(dst));
            io.Rename(payload, dst, overwrite);
            // 发布后失败仍抛异常，注明阶段与路径；不能据异常推断目标不存在。
            try { Directory.Delete(stage); io.SyncDirectory(Parent(dst)); }
            catch (Exception e) when (IoFailure(e)) { throw new IOException($"target published; directory sync failed: {dst}", e); }
            try { foreach (Entry entry in entries) Verify(entry); }
            catch (Exception e) when (IoFailure(e)) { throw new IOException($"target published; source cleanup failed: {src}", e); }
            for (int i = entries.Count - 1; i >= 0; --i)
            {
                Entry entry = entries[i];
                // 全树已复核；删除硬链接兄弟会改变 ctime，此处仅复核身份。
                try { Verify(entry, true); io.Remove(entry.Path, entry.Info.Directory); }
                catch (Exception e) when (IoFailure(e)) { throw new IOException($"target published; source cleanup failed: {entry.Path}", e); }
                try { io.SyncDirectory(Parent(entry.Path)); }
                catch (Exception e) when (IoFailure(e)) { throw new IOException($"target published; sync after source removal failed: {entry.Path}", e); }
            }
        }
        finally
        {
            // 只回收本次临时项；清理失败不覆盖原始异常。
            Discard(stage);
        }
    }

    /// <summary>尽力回收本次私有 path；恢复临时目录清理权限，不跟随链接，不修改源或已发布目标。</summary>
    private static void Discard(string path)
    {
        try
        {
            if (!OperatingSystem.IsLinux()) return;
            Snapshot info = Stat(path);
            if (info.Directory) { File.SetUnixFileMode(path, (UnixFileMode)0x1c0); foreach (string child in Directory.GetFileSystemEntries(path)) Discard(child); Directory.Delete(path); }
            else File.Delete(path);
        }
        catch (Exception e) when (IoFailure(e)) { /* 清理错误不能覆盖原始失败。 */ }
    }

    /// <summary>移动普通文件、目录或链接；正常返回表示目标就位、源已移除；POSIX 额外执行目录同步，不承诺断电持久化。</summary>
    /// <param name="source">已有源路径；调用方必须独占源树及祖先目录。</param>
    /// <param name="target">父目录已存在的最终路径，不合并目录；同路径/硬链接别名拒绝。</param>
    /// <param name="overwrite">默认 false，内核原子拒绝覆盖；true 按 rename 类型规则替换。</param>
    /// <exception cref="IOException">任一阶段失败；发布前保留源及旧目标，尽力清理临时项；发布后可能已有目标或部分源残留，核对路径后再恢复。</exception>
    /// <remarks>Linux x64/arm64 使用 statx，仅保留普通权限、mtime、链接文本；不保证 uid/gid、ACL、xattr、稀疏及硬链接拓扑。
    /// 跨卷非端到端原子，快照检测不能替代排他访问。Windows 仅支持同卷，跳过不支持的目录同步，macOS 明确拒绝。</remarks>
    public static void MoveFile(string source, string target, bool overwrite = false) => MoveWith(source, target, overwrite, new MoveIo());

    /// <summary>不跟随 path 的 reparse point，返回卷/文件 ID；设备句柄明确拒绝。</summary>
    private static WindowsInfo WindowsStat(string path)
    {
        using SafeFileHandle handle = CreateFile(path, 0, 7, IntPtr.Zero, 3, 0x02200000, IntPtr.Zero);
        if (handle.IsInvalid) throw NativeError("open source failed");
        if (GetFileType(handle) != 1) throw new IOException("unsupported source type");
        if (!GetFileInformation(handle, out WindowsInfo info)) throw NativeError("stat source failed");
        return info;
    }

    /// <summary>Windows BY_HANDLE_FILE_INFORMATION ABI，使用文件 ID 检查硬链接别名。</summary>
    [StructLayout(LayoutKind.Sequential)]
    private struct WindowsInfo
    {
        internal uint Attributes;
        internal System.Runtime.InteropServices.ComTypes.FILETIME Creation, Access, Write;
        internal uint Volume, SizeHigh, SizeLow, Links, IndexHigh, IndexLow;
    }

    /// <summary>打开 path 的磁盘目录项；access/share/creation/flags 是 Win32 原始标记，返回拥有的句柄。</summary>
    /// <param name="path">UTF-16 路径。</param><param name="access">访问位。</param><param name="share">共享位。</param>
    /// <param name="security">安全描述符，零表示默认。</param><param name="creation">打开已有项。</param>
    /// <param name="flags">不跟随 reparse point，支持目录。</param><param name="template">模板句柄，零表示无。</param>
    /// <returns>由 SafeFileHandle 关闭的句柄，IsInvalid 表示失败。</returns>
    [DllImport("kernel32.dll", EntryPoint = "CreateFileW", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern SafeFileHandle CreateFile(string path, uint access, uint share, IntPtr security, uint creation, uint flags, IntPtr template);
    /// <summary>返回 handle 的 Win32 类型，磁盘类型为 1，句柄仍由调用方拥有。</summary>
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern uint GetFileType(SafeFileHandle handle);
    /// <summary>读取 handle 的身份到 info，返回系统成功标记。</summary>
    [DllImport("kernel32.dll", EntryPoint = "GetFileInformationByHandle", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetFileInformation(SafeFileHandle handle, out WindowsInfo info);
    /// <summary>按 flags 将 source 原子命名为 target，返回系统成功标记。</summary>
    [DllImport("kernel32.dll", EntryPoint = "MoveFileExW", CharSet = CharSet.Unicode, SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool MoveFileEx(string source, string target, uint flags);

    /// <summary>POSIX 纳秒时间 ABI，由 Linux 64 位 time_t 平台使用。</summary>
    [StructLayout(LayoutKind.Sequential)]
    private struct Timespec { internal long Seconds; internal long Nanos; }

    /// <summary>取得 path 或 fd 的 statx 快照，flags 控制链接语义，mask 为所需字段。</summary>
    [DllImport("libc", EntryPoint = "statx", SetLastError = true)]
    private static extern int Statx(int fd, string path, int flags, uint mask, out Snapshot info);
    /// <summary>将 source 排他命名为 target，两个 fd 为 AT_FDCWD，flags 为 NOREPLACE。</summary>
    [DllImport("libc", EntryPoint = "renameat2", SetLastError = true)]
    private static extern int RenameNoReplace(int sourceFd, string source, int targetFd, string target, uint flags);
    /// <summary>将 source 原子替换为 target，返回原始 POSIX 结果。</summary>
    [DllImport("libc", EntryPoint = "rename", SetLastError = true)]
    private static extern int RenamePosix(string source, string target);
    /// <summary>按 flags/mode 打开 path，返回描述符或 -1。</summary>
    [DllImport("libc", EntryPoint = "open", SetLastError = true)]
    private static extern int Open(string path, int flags, uint mode);
    /// <summary>同步 fd 的数据/目录项，返回原始 POSIX 结果。</summary>
    [DllImport("libc", EntryPoint = "fsync", SetLastError = true)]
    private static extern int Fsync(int fd);
    /// <summary>以 mode 独占创建 path 目录，返回原始 POSIX 结果。</summary>
    [DllImport("libc", EntryPoint = "mkdir", SetLastError = true)]
    private static extern int Mkdir(string path, uint mode);
    /// <summary>按 flags 将 times 应用于 fd/path，返回原始 POSIX 结果。</summary>
    [DllImport("libc", EntryPoint = "utimensat", SetLastError = true)]
    private static extern int Utimens(int fd, string path, Timespec[] times, int flags);
    /// <summary>解析 path；buffer 为零时分配新缓冲区，由调用方 free。</summary>
    [DllImport("libc", EntryPoint = "realpath", SetLastError = true)]
    private static extern IntPtr Realpath(string path, IntPtr buffer);
    /// <summary>释放 realpath 返回的 pointer；不接管其他资源。</summary>
    [DllImport("libc", EntryPoint = "free")]
    private static extern void Free(IntPtr pointer);
}
