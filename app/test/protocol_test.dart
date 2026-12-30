import 'dart:convert';

import 'package:flutter_test/flutter_test.dart';
import 'package:station_setup/protocol.dart';

void main() {
  test('replies are rebuilt from pieces, a torn one is dropped', () {
    final buffer = LineBuffer();
    final bytes = utf8.encode('rest"}\n{"leaf":"response","data":{"ok":true,"name":"°"}}\n');
    final replies = [
      for (var i = 0; i < bytes.length; i += 3)
        ...buffer.add(bytes.sublist(i, i + 3 > bytes.length ? bytes.length : i + 3)),
    ];
    expect(replies.single.leaf, 'response');
    expect(replies.single.data['name'], '°');
  });

  test('a command is one line, split to the link size', () {
    final parts = encode({'cmd': 'status'}, 5);
    expect(parts.every((p) => p.length <= 5), isTrue);
    expect(utf8.decode(parts.expand((p) => p).toList()), '{"cmd":"status"}\n');
  });

  test('only changed settings are sent, with their types', () {
    final fields = [
      {'key': 'name', 'type': 'text', 'value': 'a'},
      {'key': 'fade_s', 'type': 'number', 'value': 0},
      {'key': 'buzzer', 'type': 'flag', 'value': true},
      {'key': 'ble_pin', 'type': 'secret', 'set': true},
      {'key': 'upd_repo', 'type': 'text', 'value': 'x/y', 'read_only': true},
    ];
    expect(
        changedSettings(fields, {'name': 'a', 'fade_s': '20', 'buzzer': false, 'ble_pin': '', 'upd_repo': 'z/z'}),
        {'fade_s': 20, 'buzzer': false});
  });

  test('calibration ranges join from zero and are checked', () {
    expect(buildRows([('10', '10'), ('100.5', '40')]), [
      [0, 10, 10],
      [10, 100.5, 40],
    ]);
    expect(() => buildRows([('10', '10'), ('5', '40')]), throwsFormatException);
    expect(() => buildRows([('10', '101')]), throwsFormatException);
    expect(() => buildRows([]), throwsFormatException);
  });
}
