using System;
using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;

namespace LightweightPlayer.Packaging
{
    // Build-time only. The launcher reads the same Windows LZMS buffer format.
    public static class Payload
    {
        private const uint Lzms = 5;
        private const int BlockSizeInformationClass = 1;
        private const int InsufficientBuffer = 122;

        [DllImport("cabinet.dll", SetLastError = true)]
        [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
        private static extern bool CreateCompressor(uint algorithm, IntPtr allocation, out IntPtr compressor);

        [DllImport("cabinet.dll", SetLastError = true)]
        [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
        private static extern bool Compress(IntPtr compressor, byte[] input, UIntPtr inputSize,
            [Out] byte[] output, UIntPtr outputSize, out UIntPtr written);

        [DllImport("cabinet.dll", SetLastError = true)]
        [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
        private static extern bool SetCompressorInformation(IntPtr compressor, int informationClass,
            ref uint value, UIntPtr valueSize);

        [DllImport("cabinet.dll", SetLastError = true)]
        [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
        private static extern bool CloseCompressor(IntPtr compressor);

        public static int Write(string source, string expectedHash, string destination)
        {
            byte[] input = File.ReadAllBytes(source);
            string hash;
            using (var sha = SHA256.Create())
                hash = BitConverter.ToString(sha.ComputeHash(input)).Replace("-", "");
            if (!String.Equals(hash, expectedHash, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("This input differs from the approved payload: " + Path.GetFileName(source));

            IntPtr compressor;
            if (!CreateCompressor(Lzms, IntPtr.Zero, out compressor))
                throw new Win32Exception(Marshal.GetLastWin32Error());
            try
            {
                uint blockSize = 8 * 1024 * 1024;
                if (!SetCompressorInformation(compressor, BlockSizeInformationClass, ref blockSize, new UIntPtr(sizeof(uint))))
                    throw new Win32Exception(Marshal.GetLastWin32Error());
                UIntPtr required;
                var inputSize = new UIntPtr((uint)input.Length);
                if (Compress(compressor, input, inputSize, null, UIntPtr.Zero, out required))
                    throw new InvalidDataException("Unexpected empty compression output.");
                int error = Marshal.GetLastWin32Error();
                if (error != InsufficientBuffer)
                    throw new Win32Exception(error);
                byte[] output = new byte[checked((int)required.ToUInt64())];
                UIntPtr written;
                if (!Compress(compressor, input, inputSize, output, required, out written))
                    throw new Win32Exception(Marshal.GetLastWin32Error());
                using (var file = new FileStream(destination, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                    file.Write(output, 0, checked((int)written.ToUInt64()));
                return input.Length;
            }
            finally
            {
                CloseCompressor(compressor);
            }
        }
    }
}
