// The three lux-to-brightness tables: read, edit, save, choose the active one.
import 'package:flutter/material.dart';

import 'protocol.dart';
import 'station.dart';

class CalibrationTab extends StatefulWidget {
  const CalibrationTab(this.station, {super.key});
  final Station station;
  @override
  State<CalibrationTab> createState() => _CalibrationTabState();
}

class _Row {
  _Row(Object to, Object percent)
      : to = TextEditingController(text: '$to'),
        percent = TextEditingController(text: '$percent');
  final TextEditingController to, percent;
}

class _CalibrationTabState extends State<CalibrationTab> with AutomaticKeepAliveClientMixin {
  int _profile = 1;
  bool _active = false, _busy = true;
  List<_Row> _rows = [];
  final _margin = TextEditingController(), _wait = TextEditingController();
  String? _error;

  @override
  bool get wantKeepAlive => true;

  @override
  void initState() {
    super.initState();
    _load(1);
  }

  Future<void> _load(int profile) async {
    setState(() {
      _profile = profile;
      _busy = true;
      _error = null;
    });
    try {
      final data = await widget.station.ask('cal_get', {'profile': profile});
      if (!mounted || data['profile'] != _profile) return;
      setState(() {
        _busy = false;
        _active = data['active'] == true;
        _margin.text = '${data['hysteresis_pct']}';
        _wait.text = '${data['debounce_s']}';
        _rows = [for (final r in data['rows'] as List<dynamic>) _Row((r as List)[1] as Object, r[2] as Object)];
      });
    } catch (error) {
      if (mounted) setState(() => _error = '$error');
    }
  }

  void _say(Object message) {
    if (mounted) ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text('$message')));
  }

  Future<void> _save() async {
    try {
      final rows = buildRows([for (final r in _rows) (r.to.text, r.percent.text)]);
      final margin = int.tryParse(_margin.text), wait = int.tryParse(_wait.text);
      if (margin == null || margin < 0 || margin > 50) throw const FormatException('Margin is 0 to 50 %');
      if (wait == null || wait < 0 || wait > 3600) throw const FormatException('Wait is 0 to 3600 s');
      await widget.station
          .ask('cal_set', {'profile': _profile, 'rows': rows, 'hysteresis_pct': margin, 'debounce_s': wait});
      _say('Profile $_profile saved');
    } on FormatException catch (error) {
      _say(error.message);
    } catch (error) {
      _say(error);
    }
  }

  Future<void> _activate() async {
    try {
      await widget.station.ask('cal_activate', {'profile': _profile});
      if (mounted) setState(() => _active = true);
      _say('Profile $_profile is now in use');
    } catch (error) {
      _say(error);
    }
  }

  Widget _number(TextEditingController controller, String label) => Expanded(
        child: Padding(
          padding: const EdgeInsets.all(4),
          child: TextField(
            controller: controller,
            keyboardType: const TextInputType.numberWithOptions(decimal: true),
            decoration: InputDecoration(labelText: label, border: const OutlineInputBorder(), isDense: true),
          ),
        ),
      );

  @override
  Widget build(BuildContext context) {
    super.build(context);
    final ready = !_busy && _error == null;
    return ListView(padding: const EdgeInsets.all(12), children: [
      SegmentedButton<int>(
        segments: const [
          ButtonSegment(value: 1, label: Text('Profile 1')),
          ButtonSegment(value: 2, label: Text('Profile 2')),
          ButtonSegment(value: 3, label: Text('Profile 3')),
        ],
        selected: {_profile},
        onSelectionChanged: (s) => _load(s.first),
      ),
      if (_error != null) Padding(padding: const EdgeInsets.all(16), child: Text(_error!)),
      if (_busy && _error == null) const LinearProgressIndicator(),
      if (ready) ...[
        ListTile(
          title: Text(_active ? 'This profile is in use' : 'Not in use'),
          trailing: _active ? null : OutlinedButton(onPressed: _activate, child: const Text('Use it')),
        ),
        const Text('Each range starts where the one above ends; the first starts at 0 lux.'),
        for (final (i, r) in _rows.indexed)
          Row(key: ObjectKey(r), children: [
            _number(r.to, 'Up to, lux'),
            _number(r.percent, 'Brightness, %'),
            IconButton(
              tooltip: 'Remove range ${i + 1}',
              icon: const Icon(Icons.delete_outline),
              onPressed: _rows.length > 1 ? () => setState(() => _rows.removeAt(i)) : null,
            ),
          ]),
        TextButton.icon(
          onPressed: _rows.length < maxRows ? () => setState(() => _rows.add(_Row('', ''))) : null,
          icon: const Icon(Icons.add),
          label: const Text('Add a range'),
        ),
        Row(children: [_number(_margin, 'Margin, %'), _number(_wait, 'Wait, seconds')]),
        const SizedBox(height: 8),
        FilledButton(onPressed: _save, child: const Text('Save this profile')),
      ],
    ]);
  }
}
