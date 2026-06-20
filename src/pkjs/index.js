var Key = Object.freeze({
  messageType: 0,
  payload: 1
});

var MessageType = Object.freeze({
  watchReady: "watch_ready",
  phoneReady: "phone_ready"
});

Pebble.addEventListener("ready", function() {
  send(MessageType.phoneReady, "pkjs_ready");
});

Pebble.addEventListener("appmessage", function(event) {
  var type = readPayloadValue(event.payload, Key.messageType, "MessageType");
  if (type === MessageType.watchReady) {
    send(MessageType.phoneReady, "watch_ready_seen");
  }
});

function send(type, payload) {
  var message = {};
  message[Key.messageType] = type;
  message[Key.payload] = payload || "";
  Pebble.sendAppMessage(message, function() {}, function(error) {
    console.log("Basebble send failed: " + JSON.stringify(error));
  });
}

function readPayloadValue(payload, numericKey, namedKey) {
  if (!payload)
    return null;
  if (payload[namedKey] !== undefined && payload[namedKey] !== null)
    return payload[namedKey];
  if (payload[numericKey] !== undefined && payload[numericKey] !== null)
    return payload[numericKey];
  if (payload[String(numericKey)] !== undefined && payload[String(numericKey)] !== null)
    return payload[String(numericKey)];
  return null;
}
