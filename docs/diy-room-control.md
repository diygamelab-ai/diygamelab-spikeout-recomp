# DIY Game Lab room controls (protocol 15)

The original public lobby URL and base game protocol remain unchanged. The optional `DIV2` join suffix contains a validated edition version and one compatible-voice-capability bit. A voice-capable room rejects joins and watches without this bit before allocating a seat. The capability does not mean signed in, authorized, unmuted or speaking. This is a client declaration for compatibility/room choice, not an account authentication mechanism.

Version reporting is independent of account-name visibility. It contains only software version, per-game alias and voice capability, never account email, voice credentials or hidden fixed account identity.

Datagram type 242 periodically exchanges bounded edition/room/roster metadata between connected peers, alongside the existing protocol-15 transport. Type 241 remains the independent player identity ticket extension. Ordinary clients ignore unknown datagram types and the optional join suffix. The host reports the roster to players and spectators; compatible hosts inherit the room choice after host migration. LAN beacons append the same optional metadata. Missing metadata produces no DIY badge.

The host validates voice capability whether joined nearby, by public lobby listing or by room code. Default is All compatible versions. Voice-capable versions does not require login or an open microphone. Ordinary clients cannot display our extra UI; rejection uses the existing refusal message.

Public lobby host/update requests carry optional `diyVersion`, `voiceOnly` and `roster` fields. The DIY browser displays only fields actually returned. No lobby Worker/backend is deployed or changed here. The author's current server may omit those fields; pre-join internet edition/roster details then remain unavailable, while host-side admission and in-room peer badges still work. LAN lists can display directly advertised details. We do not substitute another lobby or encode metadata into the player's alias.

The right-side overlay reuses the previous DIY appearance: DIY Game Lab above Version - followed by the numeric version, no Test Version prefix. Player edition badges share the existing badge row without replacing network mode, mic, ping, per-game alias or privacy-filtered account name.


Arcade Link uses the same optional DIY Game Lab voice service and Sound controls.
Voice uses a separate relay connection. The cabinet links still travel directly
between players, including when voice access fails. To allow older Arcade Link
clients, choose All compatible versions. Voice-capable versions requires the
Arcade Link voice capability added in 0.2.13. A verified account and network
access to the voice service are required to use voice, even in a LAN game.
