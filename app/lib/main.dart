import 'dart:async';

import 'package:flutter/material.dart';
import 'package:universal_ble/universal_ble.dart';

import 'calibration.dart';
import 'protocol.dart';
import 'station.dart';

void main() => runApp(MaterialApp(
      title: 'Station setup',
      theme: ThemeData(colorSchemeSeed: const Color(0xFF1B6E8C)),
      darkTheme: ThemeData(colorSchemeSeed: const Color(0xFF1B6E8C), brightness: Brightness.dark),
      home: const ScanPage(),
    ));

void show(BuildContext context, Object message) {
  if (!context.mounted) return;
  ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text('$message')));
}

class ScanPage extends StatefulWidget {
  const ScanPage({super.key});
  @override
  State<ScanPage> createState() => _ScanPageState();
}

class _ScanPageState extends State<ScanPage> {
  final _found = <String, BleDevice>{};
  StreamSubscription<BleDevice>? _results;
  bool _busy = false;

  @override
  void initState() {
    super.initState();
    _results = UniversalBle.scanStream.listen((d) => setState(() => _found[d.deviceId] = d));
    WidgetsBinding.instance.addPostFrameCallback((_) => _scan());
  }

  @override
  void dispose() {
    _results?.cancel();
    super.dispose();
  }

  Future<void> _scan() async {
    try {
      await UniversalBle.requestPermissions();
      setState(_found.clear);
      await UniversalBle.stopScan();
      await UniversalBle.startScan(
        scanFilter: ScanFilter(withServices: [serviceUuid]),
        // the station sends classic advertisements
        platformConfig: PlatformConfig(android: AndroidOptions(legacy: true)),
      );
    } catch (error) {
      if (mounted) show(context, 'Cannot search: $error');
    }
  }

  Future<void> _open(BleDevice device) async {
    setState(() => _busy = true);
    final station = Station(device.deviceId, device.name ?? 'station');
    try {
      await UniversalBle.stopScan();
      await station.open();
      if (!mounted) return;
      await Navigator.of(context).push(MaterialPageRoute<void>(builder: (_) => StationPage(station)));
    } catch (error) {
      if (mounted) show(context, 'Could not connect: $error');
    } finally {
      await station.close().catchError((_) {});
      if (mounted) setState(() => _busy = false);
    }
  }

  @override
  Widget build(BuildContext context) => Scaffold(
        appBar: AppBar(title: const Text('Stations nearby')),
        floatingActionButton: FloatingActionButton.extended(
            onPressed: _busy ? null : _scan, icon: const Icon(Icons.search), label: const Text('Search')),
        body: ListView(children: [
          if (_busy) const LinearProgressIndicator(),
          if (_found.isEmpty)
            const Padding(
              padding: EdgeInsets.all(24),
              child: Text('No station yet. A station with a modem only shows itself '
                  'after a minute without internet.'),
            ),
          for (final device in _found.values)
            ListTile(
              leading: const Icon(Icons.sensors),
              title: Text(device.name ?? 'station'),
              subtitle: Text(device.deviceId),
              enabled: !_busy,
              onTap: () => _open(device),
            ),
        ]),
      );
}

class StationPage extends StatefulWidget {
  const StationPage(this.station, {super.key});
  final Station station;
  @override
  State<StationPage> createState() => _StationPageState();
}

class _StationPageState extends State<StationPage> {
  StreamSubscription<bool>? _link;

  @override
  void initState() {
    super.initState();
    _link = widget.station.connected.listen((up) {
      if (up || !mounted) return;
      show(context, 'The station disconnected (it restarts after a settings change)');
      Navigator.of(context).popUntil((r) => r.isFirst);
    });
  }

  @override
  void dispose() {
    _link?.cancel();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => DefaultTabController(
        length: 4,
        child: Scaffold(
          appBar: AppBar(
            title: Text(widget.station.name),
            bottom: const TabBar(tabs: [Tab(text: 'Live'), Tab(text: 'Settings'), Tab(text: 'Light'), Tab(text: 'Log')]),
          ),
          body: TabBarView(children: [
            LiveTab(widget.station),
            SettingsTab(widget.station),
            CalibrationTab(widget.station),
            LogTab(widget.station),
          ]),
        ),
      );
}

class LiveTab extends StatefulWidget {
  const LiveTab(this.station, {super.key});
  final Station station;
  @override
  State<LiveTab> createState() => _LiveTabState();
}

class _LiveTabState extends State<LiveTab> {
  Map<String, dynamic>? _data;
  Timer? _timer;
  double _level = 50;

  @override
  void initState() {
    super.initState();
    _read();
    _timer = Timer.periodic(const Duration(seconds: 3), (_) => _read());
  }

  @override
  void dispose() {
    _timer?.cancel();
    super.dispose();
  }

  Future<void> _read() async {
    try {
      final data = await widget.station.ask('status');
      if (mounted) setState(() => _data = data);
    } catch (_) {
      // the next tick tries again
    }
  }

  Future<void> _command(String name, [Map<String, Object?> more = const {}]) async {
    try {
      await widget.station.ask(name, more);
      await _read();
    } catch (error) {
      if (mounted) show(context, error);
    }
  }

  Widget _row(String label, Object? value) =>
      ListTile(dense: true, title: Text(label), trailing: Text('${value ?? '–'}'));

  @override
  Widget build(BuildContext context) {
    final t = _data;
    if (t == null) return const Center(child: CircularProgressIndicator());
    final climate = t['dht_ok'] == true;
    return ListView(children: [
      _row('Screen brightness', t['brightness'] == -1 ? null : '${t['brightness']} %'),
      _row('Light', t['sensor_ok'] == true ? '${t['lux']} lux' : 'sensor not available'),
      _row('Temperature', climate ? '${t['temperature_c']} °C' : 'sensor not available'),
      _row('Humidity', climate ? '${t['humidity_pct']} %' : 'sensor not available'),
      _row('H2 player', t['h2_ok'] == true ? 'reachable' : 'not reachable'),
      _row('Internet', t['internet']),
      _row('Wi-Fi signal', t['wifi_rssi'] == null ? 'not connected' : '${t['wifi_rssi']} dBm'),
      _row('Version', t['version']),
      const Divider(),
      Slider(
        value: _level,
        max: 100,
        divisions: 100,
        label: '${_level.round()} %',
        onChanged: (v) => setState(() => _level = v),
      ),
      Padding(
        padding: const EdgeInsets.symmetric(horizontal: 16),
        child: Wrap(spacing: 12, children: [
          FilledButton(
              onPressed: () => _command('brightness', {'value': _level.round()}),
              child: Text('Set ${_level.round()} %')),
          OutlinedButton(onPressed: () => _command('auto'), child: const Text('Automatic')),
        ]),
      ),
    ]);
  }
}

class SettingsTab extends StatefulWidget {
  const SettingsTab(this.station, {super.key});
  final Station station;
  @override
  State<SettingsTab> createState() => _SettingsTabState();
}

class _SettingsTabState extends State<SettingsTab> with AutomaticKeepAliveClientMixin {
  List<dynamic>? _fields;
  final _entered = <String, Object>{};
  String? _error;

  @override
  bool get wantKeepAlive => true;

  @override
  void initState() {
    super.initState();
    _load();
  }

  Future<void> _load() async {
    try {
      final data = await widget.station.ask('cfg_get');
      if (mounted) setState(() => _fields = data['fields'] as List<dynamic>);
    } catch (error) {
      if (mounted) setState(() => _error = '$error');
    }
  }

  Future<void> _save() async {
    final changes = changedSettings(_fields!, _entered);
    if (changes.isEmpty) return show(context, 'Nothing has been changed.');
    try {
      await widget.station.ask('cfg_set', {'values': changes});
      if (mounted) show(context, 'Saved. The station restarts.');
    } catch (error) {
      if (mounted) show(context, error);
    }
  }

  Widget _field(Map<String, dynamic> f) {
    final key = f['key'] as String;
    final locked = f['read_only'] == true;
    if (f['type'] == 'flag') {
      return SwitchListTile(
        title: Text('${f['label']}'),
        value: (_entered[key] ?? f['value']) as bool,
        onChanged: locked ? null : (v) => setState(() => _entered[key] = v),
      );
    }
    final secret = f['type'] == 'secret';
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 16, vertical: 6),
      child: TextFormField(
        enabled: !locked,
        obscureText: secret,
        keyboardType: f['type'] == 'number' ? TextInputType.number : TextInputType.text,
        initialValue: (_entered[key] ?? (secret ? '' : f['value'])).toString(),
        decoration: InputDecoration(
          labelText: '${f['label']}',
          helperText: secret ? (f['set'] == true ? 'set, leave empty to keep' : 'not set') : null,
          border: const OutlineInputBorder(),
        ),
        onChanged: (v) => _entered[key] = v,
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    super.build(context);
    if (_error != null) return Center(child: Text(_error!));
    final fields = _fields;
    if (fields == null) return const Center(child: CircularProgressIndicator());
    return Column(children: [
      Expanded(
        // all built at once: a field scrolled away must keep what was typed
        child: SingleChildScrollView(
          padding: const EdgeInsets.only(top: 8),
          child: Column(children: [for (final f in fields) _field(f as Map<String, dynamic>)]),
        ),
      ),
      SafeArea(
        child: Padding(
          padding: const EdgeInsets.all(8),
          child: FilledButton(onPressed: _save, child: const Text('Save changes')),
        ),
      ),
    ]);
  }
}

class LogTab extends StatefulWidget {
  const LogTab(this.station, {super.key});
  final Station station;
  @override
  State<LogTab> createState() => _LogTabState();
}

class _LogTabState extends State<LogTab> {
  late Future<Map<String, dynamic>> _log = widget.station.ask('log_get');

  @override
  Widget build(BuildContext context) => FutureBuilder(
        future: _log,
        builder: (context, snapshot) {
          if (snapshot.hasError) return Center(child: Text('${snapshot.error}'));
          if (!snapshot.hasData) return const Center(child: CircularProgressIndicator());
          final lines = (snapshot.data!['lines'] as List<dynamic>).join('\n');
          return ListView(padding: const EdgeInsets.all(12), children: [
            OutlinedButton(
                onPressed: () => setState(() {
                      _log = widget.station.ask('log_get');
                    }),
                child: const Text('Read again')),
            SelectableText(lines, style: const TextStyle(fontFamily: 'monospace', fontSize: 12)),
          ]);
        },
      );
}
