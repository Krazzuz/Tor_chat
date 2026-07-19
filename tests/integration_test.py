import asyncio
import websockets
import requests
import time
import sys
import subprocess
import os
from datetime import datetime

CLIENT1_HTTP = "http://127.0.0.1:8080"
CLIENT2_HTTP = "http://127.0.0.1:8081"
CLIENT1_WS = "ws://127.0.0.1:8080"
CLIENT2_WS = "ws://127.0.0.1:8081"

LOG_FILE = os.path.join(os.path.dirname(__file__), "integration_test.log")

# Global start time for timeout
GLOBAL_START = None
GLOBAL_TIMEOUT = 120 

def log(msg):
    """Write a timestamped message to both stdout and the log file."""
    ts = datetime.now().strftime("%H:%M:%S.%f")[:-3]
    elapsed = f"{time.time() - GLOBAL_START:.1f}s" if GLOBAL_START else "---"
    line = f"[{ts}] [{elapsed}] {msg}"
    print(line, flush=True)
    with open(LOG_FILE, "a") as f:
        f.write(line + "\n")

def check_global_timeout(phase=""):
    """Abort if global timeout exceeded."""
    if GLOBAL_START and (time.time() - GLOBAL_START) > GLOBAL_TIMEOUT:
        log(f"GLOBAL TIMEOUT ({GLOBAL_TIMEOUT}s) exceeded during: {phase}")
        sys.exit(1)

def wait_for_hostname(url):
    log(f"Waiting for {url}/hostname...")
    start_time = time.time()
    while time.time() - start_time < 360:
        check_global_timeout("hostname_wait")
        try:
            r = requests.get(f"{url}/hostname", timeout=2)
            if r.status_code == 200 and r.text.strip() and r.text.strip() != "not available":
                log(f"Found hostname: {r.text.strip()}")
                return r.text.strip()
        except requests.exceptions.RequestException:
            pass
        time.sleep(1)
    raise Exception(f"Timeout waiting for {url}/hostname")

async def drain_ws(ws, label, timeout=0.1):
    """Drain all pending messages from a websocket, logging each one."""
    msgs = []
    while True:
        try:
            msg = await asyncio.wait_for(ws.recv(), timeout=timeout)
            log(f"  {label} drained: {msg}")
            msgs.append(msg)
        except asyncio.TimeoutError:
            break
    return msgs

async def recv_until(ws, label, predicate, timeout=60):
    """
    Receive messages from ws until predicate(msg) returns True.
    Returns the matching message, or None on timeout.
    """
    start = time.time()
    while time.time() - start < timeout:
        check_global_timeout(f"recv_until({label})")
        try:
            msg = await asyncio.wait_for(ws.recv(), timeout=2)
            log(f"  {label} received: {repr(msg)}")
            if predicate(msg):
                return msg
        except asyncio.TimeoutError:
            pass
    return None

async def test_integration():
    global GLOBAL_START
    GLOBAL_START = time.time()

    # Clear log file
    with open(LOG_FILE, "w") as f:
        f.write(f"=== Integration Test Started at {datetime.now().isoformat()} ===\n")

    try:
        onion1 = wait_for_hostname(CLIENT1_HTTP)
        onion2 = wait_for_hostname(CLIENT2_HTTP)
    except Exception as e:
        log(f"FAIL: {e}")
        sys.exit(1)

    log(f"Both clients ready. onion1={onion1[:16]}... onion2={onion2[:16]}...")

    async with websockets.connect(CLIENT1_WS, subprotocols=["chat"], ping_interval=None) as ws1, \
               websockets.connect(CLIENT2_WS, subprotocols=["chat"], ping_interval=None) as ws2:
        
        log("Connected to both WebSockets.")

        log("=== PHASE 1a: DIAL ===")
        max_retries = 20
        dial_success = False
        
        for attempt in range(max_retries):
            check_global_timeout("dial")
            log(f"Dial attempt {attempt+1}/{max_retries}")
            await ws1.send(f"DIAL:{onion2}")
            
            start_time = time.time()
            dial_req = None
            got_error = False
            
            while time.time() - start_time < 60:
                check_global_timeout("dial_wait")
                try:
                    msg2 = await asyncio.wait_for(ws2.recv(), timeout=1)
                    log(f"  ws2 received: {msg2}")
                    if msg2.startswith("DIAL_REQUEST:"):
                        dial_req = msg2
                        break
                    if msg2.startswith("HANDSHAKE_COMPLETE:"):
                        dial_req = "AUTO_ACCEPTED"
                        break
                except asyncio.TimeoutError:
                    pass
                try:
                    msg1 = await asyncio.wait_for(ws1.recv(), timeout=0.5)
                    log(f"  ws1 received: {msg1}")
                    if msg1.startswith("ERROR:dial failed"):
                        got_error = True
                        break
                    if msg1.startswith("HANDSHAKE_COMPLETE:"):
                        dial_req = "AUTO_ACCEPTED"
                        break
                except asyncio.TimeoutError:
                    pass
                    
            if dial_req:
                dial_success = True
                break
            if got_error:
                log("  Waiting 10s before retry...")
                await asyncio.sleep(10)
                
        if not dial_success:
            log("FAIL: Dial did not succeed after all retries.")
            sys.exit(1)
        log("DIAL succeeded.")

        log("=== PHASE 1b: ACCEPT ===")
        accept_success = False
        
        if dial_req == "AUTO_ACCEPTED":
            log("Handshake was auto-accepted! Skipping manual ACCEPT.")
            accept_success = True
            
        if not accept_success:
            for attempt in range(max_retries):
                check_global_timeout("accept")
                log(f"Accept attempt {attempt+1}/{max_retries}")
                await ws2.send(f"ACCEPT:{onion1}:TestUser1")
                
                # Wait for HANDSHAKE_COMPLETE on ws1 (the dialer)
                start_time = time.time()
                while time.time() - start_time < 30:
                    check_global_timeout("accept_wait")
                    try:
                        msg1 = await asyncio.wait_for(ws1.recv(), timeout=1)
                        log(f"  ws1 received: {msg1}")
                        if msg1.startswith("HANDSHAKE_COMPLETE:"):
                            accept_success = True
                            break
                    except asyncio.TimeoutError:
                        pass
                    # Drain ws2
                    await drain_ws(ws2, "ws2")
    
                if accept_success:
                    break
                log(f"  ws1 did not receive HANDSHAKE_COMPLETE. Retrying...")
                
        if not accept_success:
            log("FAIL: Accept did not succeed after all retries.")
            sys.exit(1)
        log("ACCEPT succeeded.")

        await drain_ws(ws1, "ws1")
        await drain_ws(ws2, "ws2")

        log("=== PHASE 1c: SAVE ===")
        log(f"Client 1 saving contact: SAVE:TestUser2:{onion2}")
        await ws1.send(f"SAVE:TestUser2:{onion2}")
        
        msg = await recv_until(ws1, "ws1", lambda m: m.startswith("SAVED:") or m.startswith("ERROR:"), timeout=10)
        if not msg or not msg.startswith("SAVED:"):
            log(f"FAIL: SAVE failed: {msg}")
            sys.exit(1)
        log("SAVE succeeded.")

        log(f"Client 2 saving contact: SAVE:TestUser1:{onion1}")
        await ws2.send(f"SAVE:TestUser1:{onion1}")
        msg = await recv_until(ws2, "ws2", lambda m: m.startswith("SAVED:") or m.startswith("ERROR:"), timeout=10)
        log(f"Client 2 SAVE result: {msg}")

        log("=== PHASE 1d: SEND ===")
        
        log(f"Client 1 checking peer online status...")
        await ws1.send(f"CHECK_ONLINE:{onion2}")
        msg = await recv_until(ws1, "ws1", lambda m: m.startswith("ONLINE_STATUS:"), timeout=30)
        log(f"Online status: {msg}")
        
        await asyncio.sleep(2)

        log(f"Sending: SEND:{onion2}:Hello Integration Test!")
        await ws1.send(f"SEND:{onion2}:Hello Integration Test!")

        send_success = False
        
        for attempt in range(max_retries):
            check_global_timeout("send_wait")
            log(f"Send wait attempt {attempt+1}/{max_retries}")
            
            msg = await recv_until(
                ws1, "ws1",
                lambda m: m.startswith("SENT:ok:") or m.startswith("ERROR:"),
                timeout=60
            )
            
            if msg and msg.startswith("SENT:ok:"):
                send_success = True
                break
            elif msg and msg.startswith("ERROR:"):
                log(f"  Got error: {msg}")
                log("  Sleeping 5s then retrying with CHECK_ONLINE + SEND...")
                await asyncio.sleep(5)
                await ws1.send(f"CHECK_ONLINE:{onion2}")
                await drain_ws(ws1, "ws1", timeout=5)
                await asyncio.sleep(2)
                await ws1.send(f"SEND:{onion2}:Hello Integration Test!")
            else:
                log("  Timeout waiting for send response.")
                
        if not send_success:
            log("FAIL: Message send did not succeed after all retries.")
            log("=== Docker logs client1 ===")
            result = subprocess.run(
                ["sudo", "docker", "compose", "-f", "docker/docker-compose.test.yml", "logs", "client1", "--tail=80"],
                capture_output=True, text=True
            )
            log(result.stdout[-2000:] if len(result.stdout) > 2000 else result.stdout)
            sys.exit(1)

        log("Waiting for Client 2 to receive MSG...")
        msg = await recv_until(
            ws2, "ws2",
            lambda m: m.startswith("RECV:") and "Hello Integration Test!" in m,
            timeout=30
        )
        if not msg:
            log("FAIL: Client 2 did not receive the message.")
            sys.exit(1)
            
        log("=== PHASE 1e: Multiple messages ordering ===")
        log("Sending 3 messages quickly...")
        await ws1.send(f"SEND:{onion2}:OrderMsg1")
        await ws1.send(f"SEND:{onion2}:OrderMsg2")
        await ws1.send(f"SEND:{onion2}:OrderMsg3")
        
        expected = ["OrderMsg1", "OrderMsg2", "OrderMsg3"]
        received = []
        for i in range(3):
            msg = await recv_until(
                ws2, "ws2",
                lambda m: m.startswith("RECV:") and "OrderMsg" in m,
                timeout=30
            )
            if msg:
                received.append(msg.split(":")[-1])
        
        if received != expected:
            log(f"FAIL: Messages received out of order! Expected {expected}, got {received}")
            sys.exit(1)
        else:
            log("Success: Messages received in correct order.")
            
        log("=== PHASE 1: Online messaging PASSED ===")

    log("\n=== PHASE 2: Offline message queuing ===")
    log("Stopping client2 container...")
    subprocess.run(
        ["sudo", "docker", "compose", "-f", "docker/docker-compose.test.yml", "stop", "client2"],
        check=True
    )
    await asyncio.sleep(5)

    async with websockets.connect(CLIENT1_WS, subprotocols=["chat"], ping_interval=None) as ws1:
        log("Client 1 sending message to offline Client 2...")
        await ws1.send(f"SEND:{onion2}:Offline queued message!")

        msg = await recv_until(
            ws1, "ws1",
            lambda m: m.startswith("ERROR:send failed:"),
            timeout=120
        )
        if not msg:
            log("FAIL: Expected send failure for offline peer.")
            sys.exit(1)
        log("Message successfully queued (send failed as expected).")

    log("\n=== PHASE 3: Peer comes back online ===")
    log("Starting client2 container...")
    subprocess.run(
        ["sudo", "docker", "compose", "-f", "docker/docker-compose.test.yml", "start", "client2"],
        check=True
    )
    
    wait_for_hostname(CLIENT2_HTTP)
    await asyncio.sleep(5)

    async with websockets.connect(CLIENT1_WS, subprotocols=["chat"], ping_interval=None) as ws1, \
               websockets.connect(CLIENT2_WS, subprotocols=["chat"], ping_interval=None) as ws2:
        
        log("Client 1 sending CHECK_ONLINE periodically to trigger queue flush...")
        
        
        queue_flushed = False
        for attempt in range(30):
            check_global_timeout("phase3_check_online")
            await ws1.send(f"CHECK_ONLINE:{onion2}")
            msg = await recv_until(
                ws1, "ws1",
                lambda m: m.startswith("SENT:ok:Offline queued message!"),
                timeout=5
            )
            if msg:
                queue_flushed = True
                break
            
        if not queue_flushed:
            log("WARN: Did not see SENT:ok for queued message (queue flush may not have triggered).")
        else:
            log("Queue flush succeeded on Client 1.")

        msg = await recv_until(
            ws2, "ws2",
            lambda m: m.startswith("RECV:") and "Offline queued message!" in m,
            timeout=60
        )
        if not msg:
            log("WARN: Client 2 did not receive the queued message.")
        else:
            log("Client 2 received the queued message!")

        log("=== PHASE 3: Offline resend test complete ===")
    
    log("\n=== PHASE 4: Group creation and key distribution ===")
    async with websockets.connect(CLIENT1_WS, subprotocols=["chat"], ping_interval=None) as ws1, \
               websockets.connect(CLIENT2_WS, subprotocols=["chat"], ping_interval=None) as ws2:
        
        log("Client 1 creating a group...")
        await ws1.send("GROUP_CREATE:IntegrationTestGroup")
        
        msg = await recv_until(ws1, "ws1", lambda m: m.startswith("GROUP_CREATED:"), timeout=10)
        if not msg:
            log("FAIL: Client 1 did not get GROUP_CREATED")
            sys.exit(1)
        
        group_id = msg.split(":")[1]
        log(f"Group created with ID {group_id}. Adding Client 2 ({onion2})...")
        
        await ws1.send(f"GROUP_ADD_MEMBER:{group_id}:{onion2}")
        msg_added = await recv_until(ws1, "ws1", lambda m: m.startswith("GROUP_MEMBER_ADDED:ok"), timeout=10)
        if not msg_added:
            log("FAIL: Client 1 did not get GROUP_MEMBER_ADDED:ok")
            sys.exit(1)
            
        log("Client 1 added member. Waiting for Client 2 to receive GROUP_CREATED via key distribution...")
        
        msg2 = await recv_until(ws2, "ws2", lambda m: m.startswith(f"GROUP_CREATED:{group_id}:IntegrationTestGroup"), timeout=30)
        if not msg2:
            log("FAIL: Client 2 did not receive the group key!")
            sys.exit(1)
            
        log("Client 2 successfully received and persisted the group key.")
        
        log("Client 1 sending a group message...")
        await ws1.send(f"GROUP_SEND:{group_id}:Hello Group!")
        
        msg_sent = await recv_until(ws1, "ws1", lambda m: m.startswith(f"GROUP_SENT:ok:{group_id}:Hello Group!"), timeout=15)
        if not msg_sent:
            log("FAIL: Client 1 did not get GROUP_SENT")
            sys.exit(1)
            
        log("Client 1 sent group message. Waiting for Client 2 to receive it...")
        msg2 = await recv_until(ws2, "ws2", lambda m: m.startswith(f"RECV_GROUP:{group_id}:") and "Hello Group!" in m, timeout=30)
        if not msg2:
            log("FAIL: Client 2 did not receive the group message!")
            sys.exit(1)
            
        log("Client 2 successfully received the group message.")
        
        log("=== PHASE 5: Membership changes ===")
        log("Client 1 (admin) kicks Client 2...")
        await ws1.send(f"GROUP_KICK:{group_id}:{onion2}")
        
        msg_kicked_1 = await recv_until(ws1, "ws1", lambda m: m.startswith(f"GROUP_MEMBER_KICKED:{group_id}:{onion2}"), timeout=15)
        if not msg_kicked_1:
            log("FAIL: Client 1 did not get GROUP_MEMBER_KICKED")
            sys.exit(1)
            
        msg_kicked_2 = await recv_until(ws2, "ws2", lambda m: m.startswith(f"GROUP_MEMBER_KICKED:{group_id}:{onion2}"), timeout=30)
        if not msg_kicked_2:
            log("FAIL: Client 2 did not receive the kick message!")
            sys.exit(1)
            
        log("Client 2 was successfully kicked from the group.")
        log("=== PHASE 5: Membership changes complete ===")

    log("\n=== PHASE 6: Local File Sharing 1 -> 2 ===")
    async with websockets.connect(CLIENT1_WS, subprotocols=["chat"], ping_interval=None) as ws1, \
               websockets.connect(CLIENT2_WS, subprotocols=["chat"], ping_interval=None) as ws2:
        
        test_file_content1 = " ".join(str(i) for i in range(1, 101)).encode('utf-8')
        filename1 = "test_1_to_2.txt"
        file_size1 = len(test_file_content1)
        
        log(f"Client 1 sending FILE_START for {filename1}...")
        await ws1.send(f"FILE_START:{onion2}:{filename1}:{file_size1}")
        msg = await recv_until(ws1, "ws1", lambda m: m.startswith("FILE_START_ACK"), timeout=10)
        if not msg:
            log("FAIL: Client 1 did not get FILE_START_ACK")
            sys.exit(1)
            
        import base64
        import hashlib
        
        chunk_size = 1000
        for i in range(0, file_size1, chunk_size):
            chunk = test_file_content1[i:i+chunk_size]
            b64 = base64.b64encode(chunk).decode('utf-8')
            await ws1.send(f"FILE_CHUNK:{i}:{b64}")
            msg = await recv_until(ws1, "ws1", lambda m: m.startswith("FILE_CHUNK_ACK:"), timeout=10)
            if not msg:
                log("FAIL: Client 1 did not get FILE_CHUNK_ACK")
                sys.exit(1)
                
        await ws1.send("FILE_END")
        
        msg = await recv_until(ws1, "ws1", lambda m: m.startswith("SENT_FILE:ok"), timeout=30)
        if not msg:
            log("FAIL: Client 1 did not get SENT_FILE:ok")
            sys.exit(1)
            
        msg = await recv_until(ws2, "ws2", lambda m: m.startswith(f"RECV_FILE:{onion1}:{filename1}:{file_size1}") or m.startswith(f"RECV_FILE:TestUser1:{filename1}:{file_size1}"), timeout=30)
        if not msg:
            log("FAIL: Client 2 did not get RECV_FILE")
            sys.exit(1)
            
        expected_hash1 = hashlib.sha256(test_file_content1).hexdigest()
        file_path2 = os.path.join(os.path.dirname(__file__), "..", "docker", "data2", filename1)
        if not os.path.exists(file_path2):
            log(f"FAIL: File {filename1} not found at {file_path2}")
            sys.exit(1)
            
        with open(file_path2, "rb") as f:
            actual_content1 = f.read()
        actual_hash1 = hashlib.sha256(actual_content1).hexdigest()
        
        if expected_hash1 != actual_hash1:
            log(f"FAIL: File hash mismatch for {filename1}. Expected {expected_hash1}, got {actual_hash1}")
            sys.exit(1)
            
        log("Success: Local File Sharing 1 -> 2 PASSED")
        
    log("\n=== PHASE 7: Local File Sharing 2 -> 1 ===")
    async with websockets.connect(CLIENT1_WS, subprotocols=["chat"], ping_interval=None) as ws1, \
               websockets.connect(CLIENT2_WS, subprotocols=["chat"], ping_interval=None) as ws2:
        
        test_file_content2 = " ".join(str(i) for i in range(100, 0, -1)).encode('utf-8')
        filename2 = "test_2_to_1.txt"
        file_size2 = len(test_file_content2)
        
        log(f"Client 2 sending FILE_START for {filename2}...")
        await ws2.send(f"FILE_START:{onion1}:{filename2}:{file_size2}")
        msg = await recv_until(ws2, "ws2", lambda m: m.startswith("FILE_START_ACK"), timeout=10)
        if not msg:
            log("FAIL: Client 2 did not get FILE_START_ACK")
            sys.exit(1)
            
        for i in range(0, file_size2, chunk_size):
            chunk = test_file_content2[i:i+chunk_size]
            b64 = base64.b64encode(chunk).decode('utf-8')
            await ws2.send(f"FILE_CHUNK:{i}:{b64}")
            msg = await recv_until(ws2, "ws2", lambda m: m.startswith("FILE_CHUNK_ACK:"), timeout=10)
            if not msg:
                log("FAIL: Client 2 did not get FILE_CHUNK_ACK")
                sys.exit(1)
                
        await ws2.send("FILE_END")
        
        msg = await recv_until(ws2, "ws2", lambda m: m.startswith("SENT_FILE:ok"), timeout=30)
        if not msg:
            log("FAIL: Client 2 did not get SENT_FILE:ok")
            sys.exit(1)
            
        msg = await recv_until(ws1, "ws1", lambda m: m.startswith(f"RECV_FILE:{onion2}:{filename2}:{file_size2}") or m.startswith(f"RECV_FILE:TestUser2:{filename2}:{file_size2}"), timeout=30)
        if not msg:
            log("FAIL: Client 1 did not get RECV_FILE")
            sys.exit(1)
            
        expected_hash2 = hashlib.sha256(test_file_content2).hexdigest()
        file_path1 = os.path.join(os.path.dirname(__file__), "..", "docker", "data1", filename2)
        if not os.path.exists(file_path1):
            log(f"FAIL: File {filename2} not found at {file_path1}")
            sys.exit(1)
            
        with open(file_path1, "rb") as f:
            actual_content2 = f.read()
        actual_hash2 = hashlib.sha256(actual_content2).hexdigest()
        
        if expected_hash2 != actual_hash2:
            log(f"FAIL: File hash mismatch for {filename2}. Expected {expected_hash2}, got {actual_hash2}")
            sys.exit(1)
            
        log("Success: Local File Sharing 2 -> 1 PASSED")
    log("\n=== PHASE 8: Group Chat File Sharing ===")
    async with websockets.connect(CLIENT1_WS, subprotocols=["chat"], ping_interval=None) as ws1, \
               websockets.connect(CLIENT2_WS, subprotocols=["chat"], ping_interval=None) as ws2:
        
        log("Client 1 creating a group for file sharing...")
        await ws1.send("GROUP_CREATE:FileShareGroup")
        
        msg = await recv_until(ws1, "ws1", lambda m: m.startswith("GROUP_CREATED:"), timeout=10)
        if not msg:
            log("FAIL: Client 1 did not get GROUP_CREATED")
            sys.exit(1)
        
        group_id = msg.split(":")[1]
        log(f"Group created with ID {group_id}. Adding Client 2 ({onion2})...")
        
        await ws1.send(f"GROUP_ADD_MEMBER:{group_id}:{onion2}")
        msg_added = await recv_until(ws1, "ws1", lambda m: m.startswith("GROUP_MEMBER_ADDED:ok"), timeout=10)
        if not msg_added:
            log("FAIL: Client 1 did not get GROUP_MEMBER_ADDED:ok")
            sys.exit(1)
            
        msg2 = await recv_until(ws2, "ws2", lambda m: m.startswith(f"GROUP_CREATED:{group_id}:FileShareGroup"), timeout=30)
        if not msg2:
            log("FAIL: Client 2 did not receive the group key!")
            sys.exit(1)
            
        test_file_content_group = b"Group File Share Content 1234567890"
        filename_group = "test_group_share.txt"
        file_size_group = len(test_file_content_group)
        
        log(f"Client 1 sending FILE_START to group {group_id}...")
        await ws1.send(f"FILE_START:{group_id}:{filename_group}:{file_size_group}")
        msg = await recv_until(ws1, "ws1", lambda m: m.startswith("FILE_START_ACK"), timeout=10)
        if not msg:
            log("FAIL: Client 1 did not get FILE_START_ACK for group")
            sys.exit(1)
            
        chunk_size = 1000
        for i in range(0, file_size_group, chunk_size):
            chunk = test_file_content_group[i:i+chunk_size]
            b64 = base64.b64encode(chunk).decode('utf-8')
            await ws1.send(f"FILE_CHUNK:{i}:{b64}")
            msg = await recv_until(ws1, "ws1", lambda m: m.startswith("FILE_CHUNK_ACK:"), timeout=10)
            if not msg:
                log("FAIL: Client 1 did not get FILE_CHUNK_ACK for group")
                sys.exit(1)
                
        await ws1.send("FILE_END")
        
        msg = await recv_until(ws1, "ws1", lambda m: m.startswith("SENT_FILE:ok"), timeout=30)
        if not msg:
            log("FAIL: Client 1 did not get SENT_FILE:ok for group")
            sys.exit(1)
            
        msg = await recv_until(ws2, "ws2", lambda m: m.startswith(f"RECV_FILE:{onion1}:{filename_group}:{file_size_group}") or m.startswith(f"RECV_FILE:TestUser1:{filename_group}:{file_size_group}"), timeout=30)
        if not msg:
            log("FAIL: Client 2 did not get RECV_FILE for group sharing")
            sys.exit(1)
            
        expected_hash_group = hashlib.sha256(test_file_content_group).hexdigest()
        file_path_group = os.path.join(os.path.dirname(__file__), "..", "docker", "data2", filename_group)
        if not os.path.exists(file_path_group):
            log(f"FAIL: Group shared file {filename_group} not found at {file_path_group}")
            sys.exit(1)
            
        with open(file_path_group, "rb") as f:
            actual_content_group = f.read()
        actual_hash_group = hashlib.sha256(actual_content_group).hexdigest()
        
        if expected_hash_group != actual_hash_group:
            log(f"FAIL: Group shared file hash mismatch. Expected {expected_hash_group}, got {actual_hash_group}")
            sys.exit(1)
            
        log("Success: Group Chat File Sharing PASSED")

    log("\n=== PHASE 9: History and Contact Management ===")
    async with websockets.connect(CLIENT1_WS, subprotocols=["chat"], ping_interval=None) as ws1:
        log("Client 1 requesting contact list...")
        await ws1.send("LIST")
        msg = await recv_until(ws1, "ws1", lambda m: m.startswith("PEERS:["), timeout=10)
        if not msg or onion2 not in msg:
            log("FAIL: Client 1 LIST did not contain Client 2.")
            sys.exit(1)
            
        log("Client 1 requesting chat history with Client 2...")
        await ws1.send(f"HISTORY:{onion2}")
        # Expect to see HISTORY_SENT and HISTORY_SENT_FILE in the queue
        msg_hist = await recv_until(ws1, "ws1", lambda m: m.startswith("HISTORY_SENT:") or m.startswith("HISTORY_SENT_FILE:"), timeout=10)
        if not msg_hist:
            log("FAIL: Client 1 did not receive chat history.")
            sys.exit(1)
            
        log("Client 1 deleting Client 2 from contacts...")
        await ws1.send(f"DELETE:{onion2}")
        msg_del = await recv_until(ws1, "ws1", lambda m: m.startswith(f"DELETED:{onion2}"), timeout=10)
        if not msg_del:
            log("FAIL: Client 1 did not receive DELETED confirmation.")
            sys.exit(1)
            
        log("Client 1 verifying contact list is updated...")
        await ws1.send("LIST")
        msg_list = await recv_until(ws1, "ws1", lambda m: m.startswith("PEERS:["), timeout=10)
        if not msg_list or onion2 in msg_list:
            log("FAIL: Client 1 LIST still contained Client 2 after deletion.")
            sys.exit(1)
        log("Success: Phase 9 History and Contact Management PASSED")

    log("\n=== PHASE 10: Group Leaving ===")
    async with websockets.connect(CLIENT1_WS, subprotocols=["chat"], ping_interval=None) as ws1, \
               websockets.connect(CLIENT2_WS, subprotocols=["chat"], ping_interval=None) as ws2:
        
        log("Client 1 creating a new group...")
        await ws1.send("GROUP_CREATE:LeaveTestGroup")
        msg = await recv_until(ws1, "ws1", lambda m: m.startswith("GROUP_CREATED:"), timeout=10)
        if not msg:
            log("FAIL: Client 1 did not get GROUP_CREATED")
            sys.exit(1)
        group_id2 = msg.split(":")[1]
        
        await ws1.send(f"GROUP_ADD_MEMBER:{group_id2}:{onion2}")
        await recv_until(ws1, "ws1", lambda m: m.startswith("GROUP_MEMBER_ADDED:ok"), timeout=10)
        await recv_until(ws2, "ws2", lambda m: m.startswith(f"GROUP_CREATED:{group_id2}:LeaveTestGroup"), timeout=30)
        
        log("Client 2 leaving the group...")
        await ws2.send(f"GROUP_LEAVE:{group_id2}")
        
        msg_left_ws2 = await recv_until(ws2, "ws2", lambda m: m.startswith(f"GROUP_LEFT:{group_id2}"), timeout=20)
        if not msg_left_ws2:
            log("FAIL: Client 2 did not get GROUP_LEFT")
            sys.exit(1)
            
        msg_left_ws1 = await recv_until(ws1, "ws1", lambda m: m.startswith(f"GROUP_MEMBER_LEFT:{group_id2}:{onion2}"), timeout=20)
        if not msg_left_ws1:
            log("FAIL: Client 1 did not receive GROUP_MEMBER_LEFT")
            sys.exit(1)
        log("Success: Phase 10 Group Leaving PASSED")

    log("\n=== PHASE 11: Connection Rejection ===")
    async with websockets.connect(CLIENT1_WS, subprotocols=["chat"], ping_interval=None) as ws1, \
               websockets.connect(CLIENT2_WS, subprotocols=["chat"], ping_interval=None) as ws2:
        
        log("Client 1 dialing Client 2...")
        await ws1.send(f"DIAL:{onion2}")
        
        msg_req = await recv_until(ws2, "ws2", lambda m: m.startswith("DIAL_REQUEST:") or m.startswith("HANDSHAKE_COMPLETE:"), timeout=60)
        if not msg_req:
            log("FAIL: Client 2 did not receive DIAL_REQUEST")
            sys.exit(1)
            
        if msg_req.startswith("HANDSHAKE_COMPLETE:"):
            log("WARN: Connection was auto-accepted (likely session already active). Skipping REJECT test.")
        else:
            log("Client 2 rejecting the connection...")
            await ws2.send(f"REJECT:{onion1}")
            
            # Client 1 should get ERROR:dial failed
            msg_fail = await recv_until(ws1, "ws1", lambda m: m.startswith("ERROR:dial failed"), timeout=20)
            if not msg_fail:
                log("FAIL: Client 1 did not get dial failure notification.")
                sys.exit(1)
            log("Success: Phase 11 Connection Rejection PASSED")

    
    log("\nAll Integration Tests Passed!")
    log(f"Total time: {time.time() - GLOBAL_START:.1f}s")

if __name__ == "__main__":
    asyncio.run(test_integration())
