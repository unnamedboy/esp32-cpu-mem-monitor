using System.Drawing;

namespace ResourceMonitorDaemon.Tests
{
    /// <summary>Tests for the embedded app and tray menu icons (<see cref="AppIcons"/>).</summary>
    internal static class AppIconTests
    {
        private static readonly int[] MenuSizes = { 16, 20, 24, 32 };

        public static readonly (string Name, Action Run)[] All =
        {
            ("App icon contains every size from 16 to 256", () =>
            {
                using var stream = typeof(AppIcons).Assembly.GetManifestResourceStream("ResourceMonitorDaemon.Icons.AppIcon.ico");
                AssertTrue(stream != null, "AppIcon.ico is embedded");
                using var reader = new BinaryReader(stream!);
                reader.ReadUInt16();                    // reserved
                AssertEqual((ushort)1, reader.ReadUInt16()); // type: icon
                var count = reader.ReadUInt16();
                var widths = new List<int>();
                for (var i = 0; i < count; i++)
                {
                    var width = reader.ReadByte();
                    widths.Add(width == 0 ? 256 : width);
                    reader.ReadBytes(15);               // rest of ICONDIRENTRY
                }
                widths.Sort();
                AssertEqual("16,20,24,32,40,48,64,128,256", string.Join(",", widths));
            }),
            ("AppAt returns the requested small size", () =>
            {
                using var small = AppIcons.AppAt(new Size(16, 16));
                AssertEqual(16, small.Width);
                using var medium = AppIcons.AppAt(new Size(32, 32));
                AssertEqual(32, medium.Width);
            }),
            ("Every menu icon loads at every size", () =>
            {
                foreach (var icon in Enum.GetValues<MenuIcon>())
                {
                    foreach (var size in MenuSizes)
                    {
                        var bitmap = AppIcons.Menu(icon, size);
                        AssertTrue(bitmap != null, $"{icon} {size} px loads");
                        AssertEqual(size, bitmap!.Width);
                        AssertEqual(size, bitmap.Height);
                    }
                }
            }),
            ("PickMenuSize picks the next available size", () =>
            {
                AssertEqual(16, AppIcons.PickMenuSize(12));
                AssertEqual(16, AppIcons.PickMenuSize(16));
                AssertEqual(20, AppIcons.PickMenuSize(17));
                AssertEqual(24, AppIcons.PickMenuSize(24));
                AssertEqual(32, AppIcons.PickMenuSize(25));
                AssertEqual(32, AppIcons.PickMenuSize(40));
            }),
            ("LoadMenu returns null for a missing resource", () =>
            {
                AssertTrue(AppIcons.LoadMenu("ResourceMonitorDaemon.Icons.nope_16.png") == null, "missing resource gives null");
            }),
        };

        private static void AssertTrue(bool condition, string message) => ProvisioningTests.AssertTrue(condition, message);

        private static void AssertEqual<T>(T expected, T actual) => ProvisioningTests.AssertEqual(expected, actual);
    }
}
