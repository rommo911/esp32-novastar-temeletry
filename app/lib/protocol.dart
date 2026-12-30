// The station's Bluetooth protocol (docs/ble.md): one JSON command per line out,
// one {"leaf":..,"data":..} line per reply back. No Flutter in here.
import 'dart:convert';

const serviceUuid = '6e400001-b5a3-f393-e0a9-e50e24dcca9e';
const commandUuid = '6e400002-b5a3-f393-e0a9-e50e24dcca9e';
const replyUuid = '6e400003-b5a3-f393-e0a9-e50e24dcca9e';

class Reply {
  Reply(this.leaf, this.data);
  final String leaf;
  final Map<String, dynamic> data;
}

/// Joins notifications into replies; a line may arrive in many pieces.
class LineBuffer {
  final List<int> _bytes = [];

  List<Reply> add(List<int> chunk) {
    final replies = <Reply>[];
    for (final byte in chunk) {
      if (byte != 10) {
        _bytes.add(byte);
        continue;
      }
      try {
        final line = jsonDecode(utf8.decode(_bytes)) as Map<String, dynamic>;
        replies.add(Reply(line['leaf'] as String, line['data'] as Map<String, dynamic>));
      } catch (_) {
        // the rest of a reply whose start was missed
      }
      _bytes.clear();
    }
    return replies;
  }
}

/// A command as the writes it takes.
List<List<int>> encode(Map<String, Object?> command, int size) {
  final bytes = utf8.encode('${jsonEncode(command)}\n');
  return [
    for (var at = 0; at < bytes.length; at += size)
      bytes.sublist(at, at + size > bytes.length ? bytes.length : at + size),
  ];
}

/// Which kind of reply answers a command.
String leafFor(String command) => switch (command) {
      'status' => 'telemetry',
      'cfg_get' => 'config',
      'log_get' => 'log',
      'cal_get' => 'calibration',
      _ => 'response',
    };

/// The settings that differ from what the station reported, typed as it expects.
/// An empty secret keeps the old one.
Map<String, Object> changedSettings(List<dynamic> fields, Map<String, Object> entered) {
  final changes = <String, Object>{};
  for (final field in fields.cast<Map<String, dynamic>>()) {
    final key = field['key'] as String;
    final value = entered[key];
    if (value == null || field['read_only'] == true) continue;
    switch (field['type']) {
      case 'flag':
        if (value != field['value']) changes[key] = value;
      case 'number':
        final number = int.tryParse(value as String);
        if (number != field['value']) changes[key] = number ?? value;
      case 'secret':
        if (value != '') changes[key] = value;
      default:
        if (value != field['value']) changes[key] = value;
    }
  }
  return changes;
}

const maxRows = 16; // as the station

/// A calibration table from what was typed: where each range ends and its
/// brightness. Ranges start at 0 and join, as the station demands.
List<List<num>> buildRows(List<(String, String)> entered) {
  if (entered.isEmpty || entered.length > maxRows) {
    throw const FormatException('1 to $maxRows ranges');
  }
  num from = 0;
  return [
    for (final (i, (to, percent)) in entered.indexed)
      () {
        final end = num.tryParse(to.trim());
        final level = int.tryParse(percent.trim());
        if (end == null || end <= from) {
          throw FormatException('Range ${i + 1}: "up to" must be above $from lux');
        }
        if (level == null || level < 0 || level > 100) {
          throw FormatException('Range ${i + 1}: brightness is 0 to 100');
        }
        final row = [from, end, level];
        from = end;
        return row;
      }(),
  ];
}
