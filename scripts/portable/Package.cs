using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Windows.Forms;

[assembly: AssemblyTitle("AeroNest 便携安装包")]
[assembly: AssemblyProduct("AeroNest")]
[assembly: AssemblyDescription("AeroNest 桌面卡片 · Windows 11 x64")]
[assembly: AssemblyVersion("1.0.1.0")]
[assembly: AssemblyFileVersion("1.0.1.0")]
[assembly: AssemblyInformationalVersion("1.0.1")]

namespace AeroNestPortable {
    internal static class Package {
        internal const string Version = "1.0.1";
        internal const string Folder = "AeroNest-1.0.1";
        internal const string ZipSha = "77B81CD64AB7FBC202D5D89C613AD3B1BA4EF58693F4103002C1904FD831810E";
        private const long RawBytes = 70908697;
        private const int FileCount = 78;

        internal static Stream Resource(string name) {
            var s = typeof(Package).Assembly.GetManifestResourceStream("AeroNest." + name);
            if (s == null) throw new InvalidDataException("安装包不完整，请重新获取。");
            return s;
        }

        private static string Hash(Stream stream) {
            using (var h = SHA256.Create())
                return BitConverter.ToString(h.ComputeHash(stream)).Replace("-", "");
        }

        private static Dictionary<string, string> Index() {
            var files = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            using (var reader = new StreamReader(Resource("Files"), Encoding.ASCII)) {
                string line;
                while ((line = reader.ReadLine()) != null) {
                    if (line.Length < 67 || line.Substring(64, 2) != "  ") throw new InvalidDataException();
                    string path = line.Substring(66);
                    if (path.Length > 120 || path.IndexOfAny(new [] {':','\\'}) >= 0 || path.StartsWith("/") ||
                        path.Contains("..") || path.Contains("//") || path.EndsWith("/") ||
                        path.StartsWith("data/", StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException();
                    files.Add(path, line.Substring(0, 64));
                }
            }
            if (files.Count != FileCount || !files.ContainsKey("AeroNest.exe") ||
                !files.ContainsKey("platforms/qwindows.dll")) throw new InvalidDataException();
            return files;
        }

        private static void RequirePlainDirectory(string path) {
            for (var dir = new DirectoryInfo(path); dir != null; dir = dir.Parent) {
                if (!dir.Exists || (dir.Attributes & FileAttributes.ReparsePoint) != 0)
                    throw new IOException("请选择本地磁盘上的普通文件夹，不要选择链接目录。");
            }
        }

        internal static string CheckPath(string input) {
            if (String.IsNullOrWhiteSpace(input) || input.Length < 4 || input[1] != ':' ||
                (input[2] != '\\' && input[2] != '/') || !Char.IsLetter(input[0]) || input.Substring(2).Contains(":"))
                throw new IOException("请选择本地磁盘上的文件夹。");
            string full = Path.GetFullPath(input).TrimEnd('\\');
            if (full.Length < 4 || full.Length > 150 || full.EndsWith(".") || full.EndsWith(" "))
                throw new IOException("请换一个较短的目录，路径末尾不要带空格或句号。");
            string parent = Path.GetDirectoryName(full);
            if (parent == null || !Directory.Exists(parent)) throw new IOException("请选择已存在的上级文件夹。");
            var drive = new DriveInfo(Path.GetPathRoot(full));
            if (!drive.IsReady || (drive.DriveType != DriveType.Fixed && drive.DriveType != DriveType.Removable))
                throw new IOException("请选择可写的本地磁盘或移动磁盘。");
            RequirePlainDirectory(parent);
            return full;
        }

        private static string InDirectory(string dir, string relative) {
            var candidate = Path.GetFullPath(Path.Combine(dir, relative.Replace('/', '\\')));
            if (!candidate.StartsWith(dir + "\\", StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("安装包路径异常。");
            return candidate;
        }

        internal static void Verify(string dir, Action<int> report) {
            RequirePlainDirectory(dir);
            var files = Index();
            int number = 0;
            foreach (var entry in files) {
                string path = InDirectory(dir, entry.Key);
                RequirePlainDirectory(Path.GetDirectoryName(path));
                if (!File.Exists(path) || (File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
                    throw new InvalidDataException("目录中的内容与安装包不符，请选择其他位置。");
                using (var f = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 65536, FileOptions.SequentialScan)) {
                    if (Hash(f) != entry.Value) throw new InvalidDataException("文件校验未通过：" + entry.Key);
                }
                report(82 + (++number * 17 / FileCount));
            }
        }

        // Publish exactly one new, verified directory. No writes to an existing installation.
        internal static void Extract(string requested, Action<int> report) {
            string final = CheckPath(requested);
            if (Directory.Exists(final) || File.Exists(final)) throw new IOException("目录已存在，未覆盖。请另选位置。");
            string parent = Path.GetDirectoryName(final);
            var drive = new DriveInfo(Path.GetPathRoot(final));
            if (drive.AvailableFreeSpace < RawBytes + 4194304) throw new IOException("剩余空间不足，请预留至少 76 MB。");
            string work = Path.GetFullPath(Path.Combine(parent, "AeroNest-part-" + Guid.NewGuid().ToString("N")));
            if (!String.Equals(Path.GetDirectoryName(work), parent, StringComparison.OrdinalIgnoreCase) ||
                Directory.Exists(work) || File.Exists(work)) throw new IOException("临时目录不可用。");
            var created = new List<string>();
            bool owned = false;
            try {
                using (var payload = Resource("Portable.zip")) {
                    if (Hash(payload) != ZipSha) throw new InvalidDataException("安装包校验未通过，请重新获取。");
                    payload.Position = 0;
                    var remaining = Index();
                    using (var zip = new ZipArchive(payload, ZipArchiveMode.Read, true)) {
                        if (zip.Entries.Count != FileCount) throw new InvalidDataException();
                        Directory.CreateDirectory(work);
                        owned = true;
                        RequirePlainDirectory(work);
                        long bytes = 0;
                        report(5);
                        var buffer = new byte[131072];
                        foreach (var item in zip.Entries) {
                            if (!remaining.Remove(item.FullName) || item.Length < 1 || item.Length > RawBytes - bytes)
                                throw new InvalidDataException("安装包目录异常。");
                            var path = InDirectory(work, item.FullName);
                            var subdir = Path.GetDirectoryName(path);
                            Directory.CreateDirectory(subdir);
                            RequirePlainDirectory(subdir);
                            using (var source = item.Open())
                            using (var dest = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None, 65536)) {
                                created.Add(path);
                                int length;
                                while ((length = source.Read(buffer, 0, buffer.Length)) != 0) {
                                    dest.Write(buffer, 0, length);
                                    bytes += length;
                                }
                                if (dest.Length != item.Length) throw new InvalidDataException();
                            }
                            report(5 + (int)(77L * bytes / RawBytes));
                        }
                        if (remaining.Count != 0 || bytes != RawBytes) throw new InvalidDataException();
                    }
                }
                Verify(work, report);
                if (!String.Equals(CheckPath(final), final, StringComparison.OrdinalIgnoreCase) ||
                    !String.Equals(Path.GetDirectoryName(work), Path.GetDirectoryName(final), StringComparison.OrdinalIgnoreCase) ||
                    Directory.Exists(final) || File.Exists(final)) throw new IOException("目标位置有变化，未覆盖任何文件。");
                Directory.Move(work, final);
                owned = false;
                report(100);
            } finally {
                // Only remove files created here and directories that are now empty.
                if (owned) {
                    var dirs = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                    dirs.Add(work);
                    foreach (var file in created) {
                        try {
                            var dir = Path.GetDirectoryName(file);
                            RequirePlainDirectory(dir);
                            if (!file.StartsWith(work + "\\", StringComparison.OrdinalIgnoreCase)) continue;
                            if ((File.GetAttributes(file) & FileAttributes.ReparsePoint) == 0) File.Delete(file);
                            while (dir.StartsWith(work + "\\", StringComparison.OrdinalIgnoreCase)) {
                                dirs.Add(dir);
                                dir = Path.GetDirectoryName(dir);
                            }
                        } catch (IOException) {} catch (UnauthorizedAccessException) {}
                    }
                    var ordered = new List<string>(dirs);
                    ordered.Sort((a,b) => b.Length.CompareTo(a.Length));
                    foreach (var dir in ordered) {
                        try { RequirePlainDirectory(dir); Directory.Delete(dir, false); }
                        catch (IOException) {} catch (UnauthorizedAccessException) {}
                    }
                }
            }
        }
    }

    internal static class Program {
        [STAThread]
        private static int Main(string[] args) {
            if (args.Length != 0) {
                // Offline deployment: extract only, never start the GUI or overwrite a directory.
                if (args.Length != 2 || args[0] != "--extract-only") return 2;
                try {
                    string path = Package.CheckPath(args[1]);
                    if (Directory.Exists(path) || File.Exists(path)) return 8;
                    Package.Extract(path, delegate(int value) {});
                    return 0;
                } catch (InvalidDataException) {return 13;}
                  catch (UnauthorizedAccessException) {return 5;}
                  catch (Exception) {return 1;}
            }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            try {
                using (var form = new InstallerWindow()) Application.Run(form);
                return 0;
            } catch (Exception ex) {
                MessageBox.Show(ex.Message, "AeroNest", MessageBoxButtons.OK, MessageBoxIcon.Error);
                return 1;
            }
        }
    }
}
