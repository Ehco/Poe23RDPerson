using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;

return BuildValidator.Run(args);

// Offline supported-build validator for Poe2Tpc.
//
// Poe2Tpc.ValidateBuild.exe --game-root <path> [--manifest <path>] [--runtime <path>]
// Poe2Tpc.ValidateBuild.exe --self-test
//
// SHA-256s <game-root>\PathOfExile_x64Steam.exe and matches it against config/supported-builds.json.
// Prints PASS and exits 0 only for a pinned build; anything else is a plain-message failure
// with a non-zero exit code. Never touches the game process.
internal static class BuildValidator
{
    private const string GameExecutable = "PathOfExile_x64Steam.exe";
    private const int Sha256HexLength = 64;

    public static int Run(string[] args)
    {
        if (args.Length == 1 && args[0] == "--self-test")
            return SelfTest();

        try
        {
            var options = ParseArguments(args);
            var manifest = JsonSerializer.Deserialize<Manifest>(
                File.ReadAllText(Path.GetFullPath(options.ManifestPath)),
                new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
                ?? throw new InvalidDataException("The supported-builds manifest is empty.");

            var pinned = manifest.SafeBuilds
                .Where(build => IsRealHash(build.ExeSha256))
                .ToList();
            if (pinned.Count == 0)
                throw new InvalidDataException(
                    "supported-builds.json contains no pinned builds (every exe_sha256 is still TBD). " +
                    "Validation cannot pass until the hashes are filled from the installed client. This is fail-closed behaviour, not a bug.");

            var executablePath = Path.Combine(Path.GetFullPath(options.GameRoot), GameExecutable);
            if (!File.Exists(executablePath))
                throw new FileNotFoundException($"{GameExecutable} was not found in the game root. Supply the folder that contains {GameExecutable}.", executablePath);

            var executableHash = HashFile(executablePath);
            var build = pinned.SingleOrDefault(candidate =>
                string.Equals(candidate.ExeSha256!.Trim(), executableHash, StringComparison.OrdinalIgnoreCase));
            if (build is null)
                throw new InvalidDataException(
                    $"Unsupported client build: {GameExecutable} hash {executableHash} is not pinned in supported-builds.json. " +
                    "The mod will refuse to load against this client (fail closed). Update Poe2Tpc or pin this build after validating it.");

            Console.WriteLine($"PASS: pinned build {build.ClientTag}");
            Console.WriteLine($"client_tag: {build.ClientTag}");
            Console.WriteLine($"exe_sha256: {executableHash}");
            if (!string.IsNullOrWhiteSpace(build.Notes))
                Console.WriteLine($"notes: {build.Notes}");

            if (options.RuntimePath is { } runtimePath)
            {
                var runtimeHash = HashFile(runtimePath);
                if (IsRealHash(build.DllSha256) &&
                    string.Equals(build.DllSha256!.Trim(), runtimeHash, StringComparison.OrdinalIgnoreCase))
                {
                    Console.WriteLine($"runtime dll verified: {runtimeHash}");
                }
                else
                {
                    Console.Error.WriteLine(
                        $"FAIL: poe2tpc_runtime.dll hash {runtimeHash} does not match the pinned dll_sha256 for {build.ClientTag} " +
                        "(pinned value is still TBD or belongs to a different release). The mod will refuse to load it (fail closed).");
                    return 1;
                }
            }
            else
            {
                Console.WriteLine("dll_sha256 was not checked (supply --runtime <poe2tpc_runtime.dll> to check it).");
            }
            return 0;
        }
        catch (Exception ex) when (ex is ArgumentException or IOException or InvalidDataException or UnauthorizedAccessException or JsonException)
        {
            Console.Error.WriteLine($"FAIL: {ex.Message}");
            return 1;
        }
    }

    private static bool IsRealHash(string? value) =>
        value is { Length: Sha256HexLength } &&
        value.All(Uri.IsHexDigit) &&
        !value.Contains("TBD", StringComparison.OrdinalIgnoreCase);

    private static string HashFile(string path)
    {
        using var stream = File.OpenRead(path);
        return Convert.ToHexStringLower(SHA256.HashData(stream));
    }

    private static Options ParseArguments(string[] args)
    {
        string? gameRoot = null;
        string? manifest = null;
        string? runtime = null;
        for (var index = 0; index < args.Length; index++)
        {
            switch (args[index])
            {
                case "--game-root":
                    if (gameRoot is not null) throw new ArgumentException("--game-root supplied twice.");
                    gameRoot = RequireValue(args, ref index);
                    break;
                case "--manifest":
                    if (manifest is not null) throw new ArgumentException("--manifest supplied twice.");
                    manifest = RequireValue(args, ref index);
                    break;
                case "--runtime":
                    if (runtime is not null) throw new ArgumentException("--runtime supplied twice.");
                    var runtimeCandidate = RequireValue(args, ref index);
                    if (!File.Exists(runtimeCandidate))
                        throw new FileNotFoundException("The runtime DLL does not exist.", runtimeCandidate);
                    runtime = runtimeCandidate;
                    break;
                default:
                    throw new ArgumentException($"Unknown argument: {args[index]}");
            }
        }
        // Default manifest: config/supported-builds.json next to the repository root layout,
        // then the current directory.
        manifest ??= new[]
        {
            Path.Combine(AppContext.BaseDirectory, "config", "supported-builds.json"),
            Path.Combine(Directory.GetCurrentDirectory(), "config", "supported-builds.json"),
        }.FirstOrDefault(File.Exists) ?? throw new ArgumentException("Supply --manifest (config/supported-builds.json was not found).");
        return new Options(gameRoot ?? throw new ArgumentException("Supply --game-root."), manifest, runtime);
    }

    private static string RequireValue(string[] args, ref int index)
    {
        if (++index >= args.Length) throw new ArgumentException($"Missing value after {args[index - 1]}.");
        return args[index];
    }

    // Tiny argument-shape self-test: the parser contract itself, no disk access.
    private static int SelfTest()
    {
        var checks = new (string Name, bool Pass)[]
        {
            ("--game-root <path> is accepted", Try(() => ParseArguments(new[] { "--game-root", "C:/Game", "--manifest", "supported-builds.json" }) is { GameRoot: "C:/Game" })),
            ("no arguments is rejected", TryThrows(Array.Empty<string>())),
            ("--game-root without a value is rejected", TryThrows(new[] { "--game-root" })),
            ("unknown argument is rejected", TryThrows(new[] { "--unknown", "x" })),
            ("duplicate --game-root is rejected", TryThrows(new[] { "--game-root", "A", "--game-root", "B" })),
            ("hash validation rejects TBD", !IsRealHash("TBD-fill-from-installed-client")),
            ("hash validation rejects wrong length", !IsRealHash("abcd")),
            ("hash validation accepts a real hash", IsRealHash("d3915e2599317b6670cc088ba958afb2b2f4fa8141cfd1d777ee02f9ea1fc4c4")),
            ("snake_case manifest schema binds", TryManifestSchema()),
        };
        var failed = checks.Where(check => !check.Pass).ToList();
        foreach (var (name, pass) in checks)
            Console.WriteLine($"  [{(pass ? "ok" : "FAIL")}] {name}");
        if (failed.Count > 0)
        {
            Console.WriteLine($"FAIL: self-test ({checks.Length - failed.Count}/{checks.Length} passed)");
            return 1;
        }
        Console.WriteLine($"PASS: self-test ({checks.Length}/{checks.Length} checks)");
        return 0;
    }

    private static bool Try(Func<bool> check)
    {
        try { return check(); }
        catch (ArgumentException) { return false; }
    }

    private static bool TryThrows(string[] args)
    {
        try { ParseArguments(args); return false; }
        catch (ArgumentException) { return true; }
    }

    // Regression guard: supported-builds.json uses snake_case keys; the deserializer must
    // bind them (a schema mismatch silently produces null hashes and fail-closed confusion).
    private static bool TryManifestSchema()
    {
        try
        {
            var manifest = JsonSerializer.Deserialize<Manifest>("""
                {"builds":[{"client_tag":"poe2_production/tags/0.5.5e","exe_sha256":"d3915e2599317b6670cc088ba958afb2b2f4fa8141cfd1d777ee02f9ea1fc4c4","dll_sha256":"TBD","notes":"x"}]}
                """, new JsonSerializerOptions { PropertyNameCaseInsensitive = true });
            return manifest is not null
                && manifest.SafeBuilds.Count == 1
                && manifest.SafeBuilds[0].ClientTag == "poe2_production/tags/0.5.5e"
                && IsRealHash(manifest.SafeBuilds[0].ExeSha256)
                && !IsRealHash(manifest.SafeBuilds[0].DllSha256);
        }
        catch (JsonException) { return false; }
    }

    private sealed record Options(string GameRoot, string ManifestPath, string? RuntimePath);
    private sealed record Manifest([property: JsonPropertyName("builds")] List<BuildSpec>? Builds)
    {
        public List<BuildSpec> SafeBuilds => Builds ?? throw new InvalidDataException("supported-builds.json has no builds array.");
    }
    private sealed record BuildSpec(
        [property: JsonPropertyName("client_tag")] string? ClientTag,
        [property: JsonPropertyName("exe_sha256")] string? ExeSha256,
        [property: JsonPropertyName("dll_sha256")] string? DllSha256,
        [property: JsonPropertyName("notes")] string? Notes);
}
