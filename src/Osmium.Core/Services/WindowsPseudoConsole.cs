using System.ComponentModel;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace Osmium.Core.Services;

internal sealed class WindowsPseudoConsole(nint console, SafeFileHandle job, FileStream input, FileStream output)
    : IDisposable
{
    private const uint PseudoConsoleAttribute = 0x00020016;
    private const uint ExtendedStartupInfo = 0x00080000;
    private const uint CreateSuspended = 0x00000004;
    private const uint KillOnJobClose = 0x00002000;
    private readonly object _gate = new();
    private nint _console = console;
    internal FileStream Input { get; } = input;
    internal FileStream Output { get; } = output;

    internal static bool CanStart()
    {
        if (!OperatingSystem.IsWindowsVersionAtLeast(10, 0, 17763) || !IsInteractiveDesktop()) return false;
        using var user = WindowsIdentity.GetCurrent();
        using var process = Process.GetCurrentProcess();
        return !user.IsSystem && process.SessionId != 0 &&
            !new WindowsPrincipal(user).IsInRole(WindowsBuiltInRole.Administrator);
    }

    internal static bool IsInteractiveDesktop()
    {
        nint desktop = OpenInputDesktop(0, false, 0x0001);
        if (desktop == 0) return false;
        try
        {
            var name = new StringBuilder(64);
            return GetUserObjectInformationW(desktop, 2, name, name.Capacity * sizeof(char), out _) &&
                string.Equals(name.ToString(), "Default", StringComparison.OrdinalIgnoreCase);
        }
        finally { CloseDesktop(desktop); }
    }

    internal static WindowsPseudoConsole Open()
    {
        if (!CanStart()) throw new InvalidOperationException();
        if (!CreatePipe(out var consoleInput, out var terminalInput, 0, 0)) throw new Win32Exception();
        using (consoleInput)
        {
            SafeFileHandle? terminalOutput = null;
            SafeFileHandle? childJob = null;
            FileStream? inputStream = null;
            FileStream? outputStream = null;
            nint handle = 0;
            try
            {
                if (!CreatePipe(out terminalOutput, out var consoleOutput, 0, 0)) throw new Win32Exception();
                using (consoleOutput)
                {
                    Marshal.ThrowExceptionForHR(CreatePseudoConsole(new Coord(80, 24), consoleInput, consoleOutput, 0, out handle));
                    childJob = CreateShellProcess(handle);
                }
                consoleInput.Dispose();
                inputStream = new FileStream(terminalInput, FileAccess.Write, 4096, isAsync: false);
                outputStream = new FileStream(terminalOutput, FileAccess.Read, 4096, isAsync: false);
                return new WindowsPseudoConsole(handle, childJob, inputStream, outputStream);
            }
            catch
            {
                childJob?.Dispose();
                outputStream?.Dispose();
                inputStream?.Dispose();
                terminalOutput?.Dispose();
                terminalInput.Dispose();
                if (handle != 0) ClosePseudoConsole(handle);
                throw;
            }
        }
    }

    private static SafeFileHandle CreateShellProcess(nint handle)
    {
        nuint length = 0;
        InitializeProcThreadAttributeList(0, 1, 0, ref length);
        if (length == 0) throw new Win32Exception();
        nint attributes = Marshal.AllocHGlobal(checked((nint)length));
        bool initialized = false;
        var childJob = CreateJobObjectW(0, null);
        try
        {
            if (childJob.IsInvalid) throw new Win32Exception();
            var limit = new JobLimits { Basic = new JobBasicLimits { Flags = KillOnJobClose } };
            if (!SetInformationJobObject(childJob, 9, ref limit, (uint)Marshal.SizeOf<JobLimits>())) throw new Win32Exception();
            initialized = InitializeProcThreadAttributeList(attributes, 1, 0, ref length);
            if (!initialized || !UpdateProcThreadAttribute(attributes, 0, PseudoConsoleAttribute, handle,
                (nuint)IntPtr.Size, 0, 0)) throw new Win32Exception();

            var startup = new StartupInfoEx { Size = (uint)Marshal.SizeOf<StartupInfoEx>(), Attributes = attributes };
            string executable = Path.Combine(Environment.SystemDirectory, "cmd.exe");
            var command = new StringBuilder($"\u0022{executable}\u0022 /D");
            string directory = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
            if (!CreateProcessW(executable, command, 0, 0, false, ExtendedStartupInfo | CreateSuspended,
                0, directory.Length == 0 ? null : directory, ref startup, out var child)) throw new Win32Exception();
            using var process = new SafeFileHandle(child.Process, ownsHandle: true);
            using var thread = new SafeFileHandle(child.Thread, ownsHandle: true);
            if (!AssignProcessToJobObject(childJob, process) || ResumeThread(thread) == uint.MaxValue)
            {
                int error = Marshal.GetLastWin32Error();
                TerminateProcess(process, 1);
                throw new Win32Exception(error);
            }
            return childJob;
        }
        catch
        {
            childJob.Dispose();
            throw;
        }
        finally
        {
            if (initialized) DeleteProcThreadAttributeList(attributes);
            Marshal.FreeHGlobal(attributes);
        }
    }

    internal void Resize(ushort columns, ushort rows)
    {
        lock (_gate)
        {
            if (_console != 0) ResizePseudoConsole(_console,
                new Coord((short)Math.Clamp((int)columns, 2, 1000), (short)Math.Clamp((int)rows, 2, 600)));
        }
    }

    public void Dispose()
    {
        nint handle;
        lock (_gate)
        {
            handle = _console;
            _console = 0;
        }
        if (handle == 0) return;
        job.Dispose();
        Output.Dispose();
        Input.Dispose();
        ClosePseudoConsole(handle);
    }

    [StructLayout(LayoutKind.Sequential)]
    private readonly record struct Coord(short X, short Y);

    [StructLayout(LayoutKind.Sequential)]
    private struct StartupInfoEx
    {
        internal uint Size;
        internal nint Reserved, Desktop, Title;
        internal uint X, Y, Width, Height, CharactersX, CharactersY, Fill, Flags;
        internal ushort Show, ReservedLength;
        internal nint Reserved2, Input, Output, Error, Attributes;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct ProcessInfo
    {
        internal nint Process, Thread;
        internal uint ProcessId, ThreadId;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct JobBasicLimits
    {
        internal long ProcessTime, JobTime;
        internal uint Flags;
        internal nuint MinimumWorkingSet, MaximumWorkingSet;
        internal uint ActiveProcessLimit;
        internal nuint Affinity;
        internal uint Priority, SchedulingClass;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct JobLimits
    {
        internal JobBasicLimits Basic;
        internal ulong ReadOperations, WriteOperations, OtherOperations, ReadBytes, WriteBytes, OtherBytes;
        internal nuint ProcessMemory, JobMemory, PeakProcessMemory, PeakJobMemory;
    }

    [DllImport("user32.dll", SetLastError = true)]
    private static extern nint OpenInputDesktop(uint flags, bool inherit, uint access);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern bool GetUserObjectInformationW(nint handle, int index, StringBuilder output, int size, out int required);
    [DllImport("user32.dll")]
    private static extern bool CloseDesktop(nint desktop);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool CreatePipe(out SafeFileHandle read, out SafeFileHandle write, nint security, uint size);
    [DllImport("kernel32.dll")]
    private static extern int CreatePseudoConsole(Coord size, SafeFileHandle input, SafeFileHandle output, uint flags, out nint console);
    [DllImport("kernel32.dll")]
    private static extern int ResizePseudoConsole(nint console, Coord size);
    [DllImport("kernel32.dll")]
    private static extern void ClosePseudoConsole(nint console);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool InitializeProcThreadAttributeList(nint list, int count, int flags, ref nuint size);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool UpdateProcThreadAttribute(nint list, uint flags, nuint attribute, nint value, nuint size, nint previous, nint returned);
    [DllImport("kernel32.dll")]
    private static extern void DeleteProcThreadAttributeList(nint list);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true, ExactSpelling = true)]
    private static extern bool CreateProcessW(string executable, StringBuilder arguments, nint processAttributes,
        nint threadAttributes, bool inherit, uint flags, nint environment, string? directory,
        ref StartupInfoEx startup, out ProcessInfo process);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true, ExactSpelling = true)]
    private static extern SafeFileHandle CreateJobObjectW(nint security, string? name);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool SetInformationJobObject(SafeFileHandle job, int informationClass, ref JobLimits limits, uint size);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool AssignProcessToJobObject(SafeFileHandle job, SafeFileHandle process);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern uint ResumeThread(SafeFileHandle thread);
    [DllImport("kernel32.dll")]
    private static extern bool TerminateProcess(SafeFileHandle process, uint code);
}
