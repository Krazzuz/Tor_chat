import subprocess
import sys
import time

# Colors
GREEN = "\033[92m"
RED = "\033[91m"
YELLOW = "\033[93m"
BOLD = "\033[1m"
RESET = "\033[0m"

def log_header(title):
    print(f"\n{BOLD}{YELLOW}=================================================={RESET}")
    print(f"{BOLD}{YELLOW}  {title}{RESET}")
    print(f"{BOLD}{YELLOW}=================================================={RESET}", flush=True)

def run_command(cmd, shell=False):
    """Runs a command and returns (success, output)."""
    try:
        res = subprocess.run(cmd, shell=shell, capture_output=False, text=True)
        return (res.returncode == 0)
    except Exception as e:
        print(f"Error running command {' '.join(cmd) if isinstance(cmd, list) else cmd}: {e}")
        return False

def main():
    start_time = time.time()
    c_unit_passed = False
    js_unit_passed = False
    integration_passed = False

    log_header("RUNNING C UNIT TESTS")
    c_unit_passed = run_command(["make", "test-unit"])

    log_header("RUNNING JAVASCRIPT UNIT TESTS")
    js_unit_passed = run_command(["make", "test-js"])

    if c_unit_passed and js_unit_passed:
        log_header("RUNNING INTEGRATION TESTS")
        run_command(["sudo", "docker", "compose", "-f", "docker/docker-compose.test.yml", "down"], shell=False)
        setup_ok = run_command(["sudo", "docker", "compose", "-f", "docker/docker-compose.test.yml", "up", "--build", "-d"], shell=False)
        
        if setup_ok:
            integration_passed = run_command(["./venv/bin/python3", "tests/integration_test.py"])
        else:
            print(f"{RED}Failed to start docker test containers!{RESET}")
            integration_passed = False
            
        run_command(["sudo", "docker", "compose", "-f", "docker/docker-compose.test.yml", "down"], shell=False)
    else:
        print(f"{RED}Skipping Integration Tests due to Unit Test failure.{RESET}")

    elapsed = time.time() - start_time
    print(f"\n{BOLD}{YELLOW}=================================================={RESET}")
    print(f"{BOLD}{YELLOW}                 TEST SUMMARY REPORT{RESET}")
    print(f"{BOLD}{YELLOW}=================================================={RESET}")
    
    c_unit_status = f"{GREEN}PASSED{RESET}" if c_unit_passed else f"{RED}FAILED{RESET}"
    js_unit_status = f"{GREEN}PASSED{RESET}" if js_unit_passed else f"{RED}FAILED{RESET}"
    integration_status = f"{GREEN}PASSED{RESET}" if integration_passed else f"{RED}FAILED{RESET}"
    
    print(f"  C Unit Tests:        [ {c_unit_status} ]")
    print(f"  JS Unit Tests:       [ {js_unit_status} ]")
    print(f"  Integration Tests:   [ {integration_status} ]")
    print(f"  Total Duration:      {elapsed:.1f} seconds")
    print(f"{BOLD}{YELLOW}=================================================={RESET}")

    if c_unit_passed and js_unit_passed and integration_passed:
        print(f"{BOLD}{GREEN}  STATUS: ALL TESTS PASSED! {RESET}")
        print(f"{BOLD}{YELLOW}=================================================={RESET}\n")
        sys.exit(0)
    else:
        failed_suites = []
        if not c_unit_passed:
            failed_suites.append("C Unit Tests")
        if not js_unit_passed:
            failed_suites.append("JS Unit Tests")
        if not integration_passed:
            failed_suites.append("Integration Tests")
        print(f"{BOLD}{RED}  STATUS: FAILED ({', '.join(failed_suites)}) {RESET}")
        print(f"{BOLD}{YELLOW}=================================================={RESET}\n")
        sys.exit(1)

if __name__ == "__main__":
    main()
