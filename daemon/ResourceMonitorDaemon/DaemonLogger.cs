using Microsoft.Extensions.Logging;
using System;
using System.IO;

namespace ResourceMonitorDaemon
{
    public class DaemonLoggerProvider : ILoggerProvider
    {
        private readonly string _path;
        public DaemonLoggerProvider(string path) => _path = path;
        public ILogger CreateLogger(string categoryName) => new DaemonLogger(_path);
        public void Dispose() { }
    }

    public class DaemonLogger : ILogger
    {
        // Once the log passes this size it is moved to "<path>.old" (replacing
        // any previous one), so at most two files of this size are kept.
        public const long MaxLogBytes = 5 * 1024 * 1024;

        private static readonly object WriteLock = new();
        private readonly string _path;
        public DaemonLogger(string path) => _path = path;

        // Never throws: if the move fails (for example the .old file is locked),
        // logging carries on appending to the current file.
        public static void RotateIfLarge(string path, long maxBytes)
        {
            try
            {
                var info = new FileInfo(path);
                if (info.Exists && info.Length > maxBytes)
                {
                    File.Move(path, path + ".old", overwrite: true);
                }
            }
            catch { }
        }

        public IDisposable? BeginScope<TState>(TState state) where TState : notnull => null;
        public bool IsEnabled(LogLevel logLevel) => logLevel != LogLevel.None;

        public void Log<TState>(LogLevel logLevel, EventId eventId, TState state, Exception? exception, Func<TState, Exception?, string> formatter)
        {
            try
            {
                var message = $"[{DateTime.Now:yyyy-MM-dd HH:mm:ss}] [{logLevel}] {formatter(state, exception)}{Environment.NewLine}";
                if (exception != null)
                {
                    message += exception + Environment.NewLine;
                }

                lock (WriteLock)
                {
                    RotateIfLarge(_path, MaxLogBytes);
                    File.AppendAllText(_path, message);
                }
            }
            catch { }
        }
    }
}
