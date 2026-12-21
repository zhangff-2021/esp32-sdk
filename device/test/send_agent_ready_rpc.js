const fs = require('fs');
const path = require('path');
const { Room, ConnectionState } = require('D:/work/livekit1/manager-web/node_modules/livekit-client');

function arg(name, fallback) {
  const index = process.argv.indexOf(`--${name}`);
  return index >= 0 ? process.argv[index + 1] : fallback;
}

async function main() {
  const tokenPath = arg('token', 'D:/work/livekit1/tmp/token_114.txt');
  const url = arg('url', 'wss://119.29.215.114');
  const sessionId = arg('session', 'S-1');
  const wakeId = arg('wake', 'W-1');
  const dispatchId = arg('dispatch', 'AD-1');
  const jobId = arg('job', 'AJ-1');
  const agentIdentity = arg('agent-identity', 'agent-test');
  const traceId = arg('trace', `trace-${Date.now()}`);
  const roomName = arg('room', '');
  const destination = arg('destination', '');
  const timeoutMs = Number(arg('timeout', '30000'));
  const token = fs.readFileSync(tokenPath, 'utf8').trim();

  const room = new Room({ autoSubscribe: false });
  await room.connect(url, token);
  console.log(JSON.stringify({ event: 'connected', room: room.name, participants: [...room.remoteParticipants.keys()] }));

  const deadline = Date.now() + timeoutMs;
  let participant = destination ? room.getParticipantByIdentity(destination) : null;
  while (!participant && Date.now() < deadline) {
    await new Promise(resolve => setTimeout(resolve, 200));
    participant = destination
      ? room.getParticipantByIdentity(destination)
      : [...room.remoteParticipants.values()].find(candidate => !candidate.isAgent && candidate.audioTracks.size > 0);
  }
  if (!participant) {
    console.error(JSON.stringify({ event: 'device_not_found', room: room.name, timeout_ms: timeoutMs }));
    await room.disconnect();
    process.exit(2);
  }

  const payload = JSON.stringify({
    session_id: sessionId,
    wake_id: wakeId,
    dispatch_id: dispatchId,
    job_id: jobId,
    agent_identity: agentIdentity,
    room: roomName || room.name,
    model_ready_at: new Date().toISOString(),
    trace_id: traceId,
  });
  console.log(JSON.stringify({ event: 'sending_ready', destination: participant.identity, payload }));
  const response = await room.localParticipant.performRpc({
    destinationIdentity: participant.identity,
    method: 'agent_ready',
    payload,
    responseTimeout: 10000,
  });
  console.log(JSON.stringify({ event: 'ready_response', destination: participant.identity, response }));
  await room.disconnect();
}

main().catch(error => {
  console.error(JSON.stringify({ event: 'error', message: error && error.message ? error.message : String(error) }));
  process.exit(1);
});
