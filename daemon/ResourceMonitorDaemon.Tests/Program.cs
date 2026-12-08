using ResourceMonitorDaemon;

var tests = new (string Name, Action Run)[]
{
    ("FormatPercentPayload uses invariant one-decimal formatting", () =>
    {
        AssertEqual("0.0", MetricPayloadFormatter.FormatPercentPayload(0));
        AssertEqual("42.3", MetricPayloadFormatter.FormatPercentPayload(42.26));
        AssertEqual("100.0", MetricPayloadFormatter.FormatPercentPayload(100));
    }),
    ("FormatPercentPayload clamps out-of-range values", () =>
    {
        AssertEqual("0.0", MetricPayloadFormatter.FormatPercentPayload(-0.1));
        AssertEqual("100.0", MetricPayloadFormatter.FormatPercentPayload(100.1));
    }),
    ("DaemonLogger rotates the log once it exceeds the size limit", () =>
    {
        var dir = Directory.CreateTempSubdirectory("resmon-log-test-");
        try
        {
            var path = Path.Combine(dir.FullName, "daemon.log");
            File.WriteAllText(path, "0123456789");

            DaemonLogger.RotateIfLarge(path, maxBytes: 10);
            AssertEqual("False", File.Exists(path + ".old").ToString());

            File.AppendAllText(path, "x");
            DaemonLogger.RotateIfLarge(path, maxBytes: 10);
            AssertEqual("False", File.Exists(path).ToString());
            AssertEqual("0123456789x", File.ReadAllText(path + ".old"));
        }
        finally
        {
            dir.Delete(recursive: true);
        }
    }),
    ("DaemonLogger keeps appending when rotation fails", () =>
    {
        var dir = Directory.CreateTempSubdirectory("resmon-log-test-");
        try
        {
            var path = Path.Combine(dir.FullName, "daemon.log");
            File.WriteAllText(path, "0123456789x");

            using (File.Open(path + ".old", FileMode.Create, FileAccess.ReadWrite, FileShare.None))
            {
                DaemonLogger.RotateIfLarge(path, maxBytes: 10);
                var logger = new DaemonLogger(path);
                logger.Log(Microsoft.Extensions.Logging.LogLevel.Warning, default, "still logged", null, (s, _) => s);
            }

            if (!File.ReadAllText(path).Contains("still logged"))
            {
                throw new InvalidOperationException("message was dropped");
            }
        }
        finally
        {
            dir.Delete(recursive: true);
        }
    }),
};

var failed = 0;

foreach (var test in tests)
{
    try
    {
        test.Run();
        Console.WriteLine($"PASS {test.Name}");
    }
    catch (Exception ex)
    {
        failed++;
        Console.Error.WriteLine($"FAIL {test.Name}: {ex.Message}");
    }
}

return failed == 0 ? 0 : 1;

static void AssertEqual(string expected, string actual)
{
    if (expected != actual)
    {
        throw new InvalidOperationException($"expected '{expected}', got '{actual}'");
    }
}
