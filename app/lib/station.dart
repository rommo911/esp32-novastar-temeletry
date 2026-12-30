// One connected, paired station.
import 'dart:async';
import 'dart:typed_data';

import 'package:universal_ble/universal_ble.dart';

import 'protocol.dart';

class Station {
  Station(this.id, this.name);
  final String id, name;

  final _buffer = LineBuffer();
  final _replies = StreamController<Reply>.broadcast();
  StreamSubscription<Uint8List>? _values;
  Future<void> _queue = Future.value();
  int _chunk = 20;

  Stream<bool> get connected => UniversalBle.connectionStream(id);

  Future<void> open() async {
    await UniversalBle.connect(id, timeout: const Duration(seconds: 20));
    await UniversalBle.discoverServices(id);
    try {
      _chunk = await UniversalBle.requestMtu(id, 247) - 3;
    } catch (_) {
      // the small default works too
    }
    // the phone asks for the station's 6-digit code
    if (await UniversalBle.isPaired(id) != true) {
      await UniversalBle.pair(id, timeout: const Duration(seconds: 60));
    }
    _values = UniversalBle.characteristicValueStream(id, replyUuid)
        .listen((bytes) => _buffer.add(bytes).forEach(_replies.add));
    await UniversalBle.subscribeNotifications(id, serviceUuid, replyUuid);
  }

  Future<void> close() async {
    await _values?.cancel();
    await UniversalBle.disconnect(id);
  }

  /// Sends a command and waits for its answer; one at a time.
  Future<Map<String, dynamic>> ask(String command, [Map<String, Object?> more = const {}]) {
    final answer = _queue.then((_) async {
      final reply = _replies.stream
          .firstWhere((r) => r.leaf == leafFor(command))
          .timeout(const Duration(seconds: 15));
      reply.ignore(); // a failed write reports first
      for (final part in encode({'cmd': command, ...more}, _chunk)) {
        await UniversalBle.write(id, serviceUuid, commandUuid, Uint8List.fromList(part));
      }
      final data = (await reply).data;
      if (data['ok'] == false) {
        throw StateError([data['field'], data['error']].whereType<String>().join(': '));
      }
      return data;
    });
    _queue = answer.then((_) {}, onError: (_) {});
    return answer;
  }
}
