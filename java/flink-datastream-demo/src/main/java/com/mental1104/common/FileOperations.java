package com.mental1104.common;

import com.sun.jna.Function;
import com.sun.jna.Native;
import com.sun.jna.NativeLibrary;
import com.sun.jna.Platform;
import com.sun.jna.WString;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.channels.FileChannel;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.NoSuchFileException;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.nio.file.attribute.BasicFileAttributeView;
import java.nio.file.attribute.BasicFileAttributes;
import java.nio.file.attribute.FileTime;
import java.nio.file.attribute.PosixFilePermissions;
import java.time.Instant;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import java.util.stream.Collectors;
import java.util.stream.Stream;

/** 文件、目录和符号链接的移动；无共享可变状态，目录不合并，链接不跟随。 */
public final class FileOperations {
  /** 工具类只提供静态入口，不创建实例。 */
  private FileOperations() {}

  /** 原生命名失败，保留 errno 以便只对 EXDEV 降级。 */
  static final class NativeIOException extends IOException {
    private static final long serialVersionUID = 1L;
    final int code;

    /** 保存 code 系统错误，operation 为 ASCII 失败阶段。 */
    NativeIOException(int code, String operation) {
      super(operation + " (native error " + code + ")");
      this.code = code;
    }
  }

  /** 不跟随链接的文件快照，把动态平台属性限制在读取边界。 */
  private static final class Entry {
    final Path path;
    final BasicFileAttributes basic;
    final int mode;
    final FileTime changed;

    /** 读取 path 的身份、普通权限与时间；跨卷清理需要稳定的文件标识。 */
    Entry(Path path) throws IOException {
      this.path = path;
      this.basic = Files.readAttributes(path, BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS);
      if (basic.fileKey() == null && !Platform.isWindows())
        throw new IOException("source identity unavailable");
      if (Platform.isLinux() || Platform.isMac()) {
        Map<String, Object> attrs =
            Files.readAttributes(path, "unix:mode,ctime", LinkOption.NOFOLLOW_LINKS);
        this.mode = (Integer) attrs.get("mode");
        this.changed = (FileTime) attrs.get("ctime");
      } else {
        this.mode = 0;
        this.changed = basic.lastModifiedTime();
      }
    }

    /**
     * 验证当前项；identityOnly 用于全树复核后的清理，忽略自身清理造成的时间变化，冲突抛
     * IOException。
     */
    void verify(boolean identityOnly) throws IOException {
      Entry now = new Entry(path);
      if (!Objects.equals(basic.fileKey(), now.basic.fileKey()) || mode != now.mode
          || (!identityOnly
              && (basic.size() != now.basic.size()
                  || !basic.lastModifiedTime().equals(now.basic.lastModifiedTime())
                  || !changed.equals(now.changed)))) {
        throw new IOException("source changed during move");
      }
    }
  }

  /** 本次调用的 I/O 边界；包内测试逐阶段替换，不修改全局状态。 */
  static class MoveIo {
    /** 原子移动 source 到 target，overwrite 控制替换；失败保留原生错误码。 */
    void rename(Path source, Path target, boolean overwrite) throws IOException {
      try {
        Native.setLastError(0);
        int rc;
        if (Platform.isWindows()) {
          Function move = NativeLibrary.getInstance("kernel32")
                              .getFunction("MoveFileExW", Function.ALT_CONVENTION);
          rc = move.invokeInt(new Object[] {
              new WString(source.toString()), new WString(target.toString()), overwrite ? 1 : 0});
          if (rc == 0)
            throw new NativeIOException(Native.getLastError(), "atomic rename failed");
        } else {
          NativeLibrary libc = NativeLibrary.getInstance(Platform.C_LIBRARY_NAME);
          if (overwrite) {
            rc = libc.getFunction("rename").invokeInt(
                new Object[] {source.toString(), target.toString()});
          } else if (Platform.isLinux()) {
            rc = libc.getFunction("renameat2")
                     .invokeInt(new Object[] {-100, source.toString(), -100, target.toString(), 1});
          } else if (Platform.isMac()) {
            rc = libc.getFunction("renamex_np")
                     .invokeInt(new Object[] {source.toString(), target.toString(), 4});
          } else
            throw new IOException("atomic no-replace rename unsupported");
          if (rc != 0)
            throw new NativeIOException(Native.getLastError(), "atomic rename failed");
        }
      } catch (UnsatisfiedLinkError e) {
        throw new IOException("native atomic rename unavailable", e);
      }
    }

    /** POSIX 同步 path 目录并外传错误；Windows 跳过不支持的目录同步，不承诺断电持久化。 */
    void syncDirectory(Path path) throws IOException {
      if (Platform.isWindows()) return;
      try (FileChannel channel = FileChannel.open(path, StandardOpenOption.READ)) {
        channel.force(true);
      }
    }

    /** 删除 path 的单个项，不递归删除未知新增项。 */
    void remove(Path path) throws IOException {
      Files.delete(path);
    }

    /** 分块复制 input 到 output，expected 是原始长度；文件由调用方关闭。 */
    void copy(FileChannel input, FileChannel output, long expected) throws IOException {
      byte[] a = new byte[65536], b = new byte[65536];
      long total = 0;
      for (;;) {
        int n = readBlock(input, a);
        if (n == 0)
          break;
        ByteBuffer bytes = ByteBuffer.wrap(a, 0, n);
        while (bytes.hasRemaining()) {
          if (output.write(bytes) == 0)
            throw new IOException("copy write made no progress");
        }
        total += n;
      }
      if (total != expected)
        throw new IOException("copy size verification failed");
      input.position(0);
      output.position(0);
      for (;;) {
        int n = readBlock(input, a), m = readBlock(output, b);
        if (n != m || !Arrays.equals(a, 0, n, b, 0, m))
          throw new IOException("copy readback verification failed");
        if (n == 0)
          break;
      }
    }
  }

  /** 读取 channel 至 buffer 满或 EOF，返回实际字节数；零进展明确报错。 */
  private static int readBlock(FileChannel channel, byte[] buffer) throws IOException {
    ByteBuffer bytes = ByteBuffer.wrap(buffer);
    while (bytes.hasRemaining()) {
      int n = channel.read(bytes);
      if (n < 0)
        break;
      if (n == 0)
        throw new IOException("copy read made no progress");
    }
    return bytes.position();
  }

  /** 返回 path 的非空父目录，调用方先将路径转为绝对形式。 */
  private static Path parent(Path path) throws IOException {
    Path result = path.getParent();
    if (result == null)
      throw new IOException("invalid move path");
    return result;
  }

  /** 为 target 恢复 entry 的普通权限和 mtime；link 时只修改链接本身。 */
  private static void restore(Path target, Entry entry, boolean link) throws IOException {
    if (!link)
      Files.setAttribute(target, "unix:mode", entry.mode & 0777, LinkOption.NOFOLLOW_LINKS);
    // JDK 11 的 setTimes 可能截断纳秒，或因拒绝打开符号链接而失败。
    // 64 位 Linux 和 macOS 的 timespec 由两个连续的 long 组成。
    if (Native.LONG_SIZE == 8 && (Platform.isLinux() || Platform.isMac())) {
      Instant access = entry.basic.lastAccessTime().toInstant();
      Instant modified = entry.basic.lastModifiedTime().toInstant();
      long[] times = {
          access.getEpochSecond(), access.getNano(), modified.getEpochSecond(), modified.getNano()};
      int noFollow = Platform.isMac() ? 0x20 : 0x100;
      try {
        Function setTimes = NativeLibrary.getInstance(Platform.C_LIBRARY_NAME).getFunction("utimensat");
        if (setTimes.invokeInt(
                new Object[] {-1, target.toAbsolutePath().toString(), times, noFollow}) != 0)
          throw new NativeIOException(Native.getLastError(), "cannot restore timestamps");
      } catch (UnsatisfiedLinkError e) {
        throw new IOException("utimensat unavailable", e);
      }
    } else {
      Files.getFileAttributeView(target, BasicFileAttributeView.class, LinkOption.NOFOLLOW_LINKS)
          .setTimes(entry.basic.lastModifiedTime(), null, null);
    }
  }

  /** 将 source 复制到私有 target，entries 追加快照，io 为本次 I/O 依赖；不跟随链接。 */
  private static void copyTree(Path source, Path target, List<Entry> entries, MoveIo io)
      throws IOException {
    Entry entry = new Entry(source);
    entries.add(entry);
    if (entry.basic.isSymbolicLink()) {
      Files.createSymbolicLink(target, Files.readSymbolicLink(source));
      restore(target, entry, true);
    } else if (entry.basic.isDirectory()) {
      Files.createDirectory(target,
          PosixFilePermissions.asFileAttribute(PosixFilePermissions.fromString("rwx------")));
      List<Path> children;
      try (Stream<Path> stream = Files.list(source)) {
        children = stream.sorted().collect(Collectors.toList());
      }
      for (Path child : children) copyTree(child, target.resolve(child.getFileName()), entries, io);
      restore(target, entry, false);
      io.syncDirectory(target);
    } else if (entry.basic.isRegularFile()) {
      try (
          FileChannel input =
              FileChannel.open(source, StandardOpenOption.READ, LinkOption.NOFOLLOW_LINKS);
          FileChannel output = FileChannel.open(target,
              java.util.Set.of(
                  StandardOpenOption.CREATE_NEW, StandardOpenOption.READ, StandardOpenOption.WRITE),
              PosixFilePermissions.asFileAttribute(PosixFilePermissions.fromString("rw-------")))) {
        io.copy(input, output, entry.basic.size());
        restore(target, entry, false);
        output.force(true);
      }
    } else
      throw new IOException("unsupported source type");
    entry.verify(false);
  }

  /** 尽力清理 stage 私有树；先恢复临时目录清理权限，不跟随链接，不覆盖原始异常。 */
  private static void discard(Path stage) {
    try {
      BasicFileAttributes info =
          Files.readAttributes(stage, BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS);
      if (info.isDirectory()) {
        Files.setPosixFilePermissions(stage, PosixFilePermissions.fromString("rwx------"));
        List<Path> children;
        try (Stream<Path> stream = Files.list(stage)) {
          children = stream.collect(Collectors.toList());
        }
        for (Path child : children) discard(child);
      }
      Files.delete(stage);
    } catch (IOException ignored) { /* 尽力清理。 */
    }
  }

  /** 执行跨卷 source 到 target 的协议；overwrite 控制最终发布，io 保留阶段边界。 */
  private static void crossMove(Path source, Path target, boolean overwrite, MoveIo io)
      throws IOException {
    if (Platform.isWindows())
      throw new IOException("cross-volume move unsupported on Windows");
    Path stage = Files.createTempDirectory(parent(target), ".move-",
        PosixFilePermissions.asFileAttribute(PosixFilePermissions.fromString("rwx------")));
    try {
      Path payload = stage.resolve("payload");
      List<Entry> entries = new ArrayList<>();
      copyTree(source, payload, entries, io);
      for (Entry entry : entries) entry.verify(false);
      io.syncDirectory(stage);
      io.syncDirectory(parent(target));
      io.rename(payload, target, overwrite);
      // 从这里开始的异常注明目标已发布；保留目标和剩余源，不回滚。
      try {
        Files.delete(stage);
        io.syncDirectory(parent(target));
      } catch (IOException e) {
        throw new IOException("target published; directory sync failed: " + target, e);
      }
      try {
        for (Entry entry : entries) entry.verify(false);
      } catch (IOException e) {
        throw new IOException("target published; source cleanup failed: " + source, e);
      }
      for (int i = entries.size() - 1; i >= 0; --i) {
        Entry entry = entries.get(i);
        // 全树已复核；删除硬链接兄弟会改变 ctime，此处只复核身份。
        try {
          entry.verify(true);
          io.remove(entry.path);
        } catch (IOException e) {
          throw new IOException("target published; source cleanup failed: " + entry.path, e);
        }
        try {
          io.syncDirectory(parent(entry.path));
        } catch (IOException e) {
          throw new IOException("target published; sync after source removal failed: " + entry.path, e);
        }
      }
    } finally {
      discard(stage);
    }
  }

  /** 用 io 移动 source 到 target，overwrite 控制原子覆盖；任一阶段失败抛 IOException，发布后注明阶段与路径。 */
  static void moveWith(Path source, Path target, boolean overwrite, MoveIo io)
      throws IOException {
    Path src = source.toAbsolutePath().normalize(), dst = target.toAbsolutePath().normalize();
    Entry entry = new Entry(src);
    if (!entry.basic.isRegularFile() && !entry.basic.isDirectory() && !entry.basic.isSymbolicLink())
      throw new IOException("unsupported source type");
    try {
      Entry other = new Entry(dst);
      // Windows 的 fileKey 可能为空。普通文件按句柄比较，避免把两个空键视为同一项。
      boolean aliases;
      if (entry.basic.fileKey() != null && other.basic.fileKey() != null)
        aliases = entry.basic.fileKey().equals(other.basic.fileKey());
      else if (entry.basic.isSymbolicLink() || other.basic.isSymbolicLink())
        aliases = src.toRealPath(LinkOption.NOFOLLOW_LINKS)
                      .equals(dst.toRealPath(LinkOption.NOFOLLOW_LINKS));
      else
        aliases = Files.isSameFile(src, dst);
      if (aliases)
        throw new IOException("source and target are aliases");
    } catch (NoSuchFileException ignored) { /* 最终冲突仍由原子命名裁决。 */
    }
    if (entry.basic.isDirectory() && parent(dst).toRealPath().startsWith(src.toRealPath()))
      throw new IOException("target is inside source");
    try {
      io.rename(src, dst, overwrite);
    } catch (NativeIOException e) {
      if (e.code != (Platform.isWindows() ? 17 : 18))
        throw e;
      crossMove(src, dst, overwrite, io);
      return;
    }
    // 覆盖 rename 遇到竞争者创建的源硬链接时可能成功却不删除源，必须检查实际效果。
    IOException sourceError = null;
    try {
      new Entry(src);
      sourceError = new IOException("source remains after rename");
    } catch (NoSuchFileException ignored) { /* 源目录项已经移除。 */
    } catch (IOException e) {
      sourceError = e;
    }
    try {
      io.syncDirectory(parent(dst));
      io.syncDirectory(parent(src));
    } catch (IOException e) {
      throw new IOException("rename completed; directory sync failed: " + src + " -> " + dst, e);
    }
    if (sourceError != null)
      throw new IOException("rename completed; source remains or cannot be checked: " + src, sourceError);
  }

  /**
   * 默认排他移动 source 到最终 target；正常返回表示目标就位、源已移除；POSIX 额外执行目录同步，不承诺断电持久化。
   * @param source 已存在源项，调用方须独占源树及祖先目录
   * @param target 父目录已存在的最终路径，不合并目录
   * @throws IOException 任一阶段失败；发布前保留源和旧目标，临时项尽力回收；发布后可能已有目标或部分源残留，不能盲目重试
   */
  public static void moveFile(Path source, Path target) throws IOException {
    moveFile(source, target, false);
  }

  /**
   * 移动普通文件、目录或链接；只有明确跨卷错误才复制、校验、同步、发布、清理。
   * @param source 已存在源项；调用方必须独占源树、祖先目录及目标父目录
   * @param target 最终路径，父目录必须存在；同路径/硬链接别名拒绝
   * @param overwrite false 使用内核排他重命名，true 按原生类型规则替换
   * @throws IOException 任一阶段失败；跨卷非端到端原子，发布后可能已有目标或部分源残留，不能盲目重试；变化检测不能替代排他访问
   * <p>跨卷只保留普通权限、mtime、链接文本；不保证 uid/gid、ACL、xattr、稀疏与硬链接拓扑。
   * Windows 仅支持同卷，跳过不支持的目录同步；非默认本地文件 provider 明确拒绝。
   */
  public static void moveFile(Path source, Path target, boolean overwrite)
      throws IOException {
    if (source.getFileSystem() != java.nio.file.FileSystems.getDefault()
        || target.getFileSystem() != java.nio.file.FileSystems.getDefault())
      throw new IOException("non-native filesystem unsupported");
    moveWith(source, target, overwrite, new MoveIo());
  }
}
