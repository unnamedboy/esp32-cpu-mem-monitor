# C# Resource Monitor Daemon Summary

## Current Role

The daemon is the Windows-side metrics client for the ESP32 CPU/MEM monitor.
It samples local CPU and memory usage once per second and publishes values to
the MQTT broker hosted by the ESP32.

The active communication contract is documented in `../COMMUNICATION.md`.

## Implemented Behavior

### Metrics

- CPU usage is sampled with `PerformanceCounter("Processor", "% Processor Time", "_Total")`.
- Memory usage is sampled through `NativeMemory.GetMemoryStatus()`.
- Each sample is logged at Debug level as CPU percentage plus RAM used/total. The daemon logs at Information and above, so samples do not appear in `daemon.log`.
- When sending is paused, sampling and logging continue but MQTT publishing is skipped.

### MQTT Publishing

- Broker host: `resmon.local`
- Broker port: `1883`
- CPU topic: `resmon/cpu`
- Memory topic: `resmon/mem`
- Payload format: invariant-culture ASCII decimal percentage with one decimal place, for example `42.3`
- Payload bounds: values are clamped to `0.0..100.0` before publishing.
- QoS: at most once.

`MetricPayloadFormatter` owns the payload formatting rule so it can be tested
without a live broker.

### Connection Handling

- The daemon attempts to connect to the ESP32 MQTT broker at startup.
- If disconnected during sampling, it attempts to reconnect.
- Reconnect uses bounded exponential backoff:
  - maximum retries: 10
  - initial backoff: 100 ms
  - maximum backoff: 10 seconds
- A lost connection or a failed publish is logged as a warning. If the session turns out to be still up after a failed publish, the daemon logs that and carries on without counting it as an outage.
- If a full retry cycle fails, the daemon logs one error and shows one tray notification for the whole outage. Later retry cycles run back to back but log only at Debug level, so a long outage does not flood the log or the notification area.
- When the broker comes back, the daemon logs how long it was unreachable.
- The host name is resolved on each connection attempt, so an ESP32 IP address change is picked up once Windows' name cache has the new address.

### Logging

- `Program.cs` registers the console logger and `DaemonLoggerProvider`, which appends Information-and-above messages, including exception stack traces, to `daemon.log`.
- Once `daemon.log` passes 5 MB it is renamed to `daemon.log.old`, replacing the previous one.

### Tray Controls

- The tray menu exposes pause/resume controls.
- The menu label updates once per second to reflect the current send state.
- The tray menu can open `daemon.log` from the executable directory.
- Exit stops the hosted service and disposes the tray icon.

## Project Structure

- `Program.cs`: configures the host and logging, registers `MonitorService`, and starts the tray UI.
- `DaemonLogger.cs`: file logger provider with size-based rotation.
- `MonitorService.cs`: owns sampling, MQTT connection, publish loop, pause/resume state, and notifications.
- `MetricPayloadFormatter.cs`: formats and clamps percentage payloads for MQTT.
- `NativeMemory.cs`: wraps Windows memory status.
- `TrayContext.cs`: owns the Windows tray menu and user interaction.
- `ResourceMonitorDaemon.Tests`: small zero-dependency test runner for pure daemon logic.

## Tests

The current C# test runner covers:

- one-decimal invariant percentage formatting;
- clamping out-of-range percentage payloads before publish;
- `daemon.log` size-based rotation.

Run it with:

```powershell
dotnet build daemon\ResourceMonitorDaemon.sln
dotnet run --project daemon\ResourceMonitorDaemon.Tests\ResourceMonitorDaemon.Tests.csproj
```

If the live daemon is running and locks the normal output files, build to a
temporary output directory:

```powershell
dotnet build daemon\ResourceMonitorDaemon.sln /p:OutDir=D:\source\esp32-cpu-mem-monitor\.tmpbuild\
dotnet .tmpbuild\ResourceMonitorDaemon.Tests.dll
```

## Current Limitations

- Broker host, port, topics, retry settings, and sampling interval are still hard-coded.
- There is no first-run setup wizard yet.
- The daemon does not provision ESP32 Wi-Fi credentials yet.
- Wi-Fi credentials must not be stored in daemon source code or logs.
- If later password recall is needed, it should be opt-in and protected with Windows DPAPI.
