package engine

import (
	"bufio"
	"encoding/json"
	"fmt"
	"net"
	"strings"
	"time"
)

type KernelClient struct {
	Addr    string
	Timeout time.Duration
}

func NewKernelClient(addr string) *KernelClient {
	if addr == "" {
		addr = "127.0.0.1:9092"
	}
	return &KernelClient{
		Addr:    addr,
		Timeout: 3 * time.Second,
	}
}

func (kc *KernelClient) CallSyscall(cmd string) (string, error) {
	conn, err := net.DialTimeout("tcp", kc.Addr, kc.Timeout)
	if err != nil {
		return "", fmt.Errorf("cannot connect to Rust Microkernel on %s: %w", kc.Addr, err)
	}
	defer conn.Close()

	_ = conn.SetDeadline(time.Now().Add(kc.Timeout))
	fmt.Fprintf(conn, "%s\n", cmd)

	scanner := bufio.NewScanner(conn)
	if scanner.Scan() {
		return scanner.Text(), nil
	}
	return "", fmt.Errorf("empty response from Microkernel")
}

// ExecuteShellCommand translates user shell input into microkernel syscalls
func (kc *KernelClient) ExecuteShellCommand(line string) (string, error) {
	trimmed := strings.TrimSpace(line)
	if trimmed == "" {
		return "", nil
	}

	parts := strings.Fields(trimmed)
	cmd := parts[0]

	switch cmd {
	case "help":
		return `NexusOS Polyglot Shell (Rust Microkernel + Google Carbon Drivers + Go Init)
Available Commands:
  uname -a          Print operating system identity & kernel version
  ps                Display running process control blocks (PCBs)
  top               Real-time task scheduling & CPU ring stats
  free              Display physical RAM, slab allocation, and page tables
  dmesg             Dump microkernel boot log & driver ring buffer
  ls [dir]          List files in Virtual File System (/proc, /dev, /etc)
  cat [file]        Read file contents from VFS (e.g. cat /proc/cpuinfo)
  spawn [name]      Spawn a new userspace process (PID > 4)
  kill [pid]        Terminate a user process by PID
  lsmod             List loaded Google Carbon device drivers
  insmod [driver]   Dynamically load a Carbon device driver into Kernel Ring 1
  driver-status     Query hardware ports & Carbon driver health
  clear             Clear virtual terminal screen`, nil

	case "uname":
		raw, err := kc.CallSyscall("SYS_UNAME")
		if err != nil {
			return "", err
		}
		var u struct {
			Sysname  string `json:"sysname"`
			Nodename string `json:"nodename"`
			Release  string `json:"release"`
			Version  string `json:"version"`
			Machine  string `json:"machine"`
		}
		_ = json.Unmarshal([]byte(raw), &u)
		return fmt.Sprintf("%s %s %s %s %s", u.Sysname, u.Nodename, u.Release, u.Version, u.Machine), nil

	case "ps", "top":
		raw, err := kc.CallSyscall("SYS_PS")
		if err != nil {
			return "", err
		}
		var pData struct {
			Processes []struct {
				Pid      int    `json:"pid"`
				Ppid     int    `json:"ppid"`
				Name     string `json:"name"`
				State    string `json:"state"`
				Ring     string `json:"ring"`
				MemoryKb int    `json:"memory_kb"`
				CpuNs    uint64 `json:"cpu_ns"`
			} `json:"processes"`
		}
		_ = json.Unmarshal([]byte(raw), &pData)

		var sb strings.Builder
		sb.WriteString("  PID  PPID  RING                    STATE    MEMORY    COMMAND\n")
		sb.WriteString("------------------------------------------------------------------\n")
		for _, p := range pData.Processes {
			sb.WriteString(fmt.Sprintf("%5d %5d  %-22s  %-7s  %5d KB  %s\n",
				p.Pid, p.Ppid, p.Ring, p.State, p.MemoryKb, p.Name))
		}
		return sb.String(), nil

	case "free":
		raw, err := kc.CallSyscall("SYS_MEMINFO")
		if err != nil {
			return "", err
		}
		var m struct {
			TotalMb      int    `json:"total_mb"`
			UsedMb       int    `json:"used_mb"`
			FreeMb       int    `json:"free_mb"`
			KernelSlabKb int    `json:"kernel_slab_kb"`
			UptimeSec    uint64 `json:"uptime_sec"`
			Ticks        uint64 `json:"ticks"`
			Syscalls     uint64 `json:"syscalls"`
		}
		_ = json.Unmarshal([]byte(raw), &m)
		return fmt.Sprintf(
			"               total        used        free      shared  buff/cache   available\n"+
				"Mem:        %8d MB %8d MB %8d MB        0 MB     512 MB  %8d MB\n"+
				"KernelSlab: %8d KB | Uptime: %d sec | PIT Ticks: %d | Syscalls: %d",
			m.TotalMb, m.UsedMb, m.FreeMb, m.FreeMb, m.KernelSlabKb, m.UptimeSec, m.Ticks, m.Syscalls,
		), nil

	case "dmesg":
		raw, err := kc.CallSyscall("SYS_DMESG")
		if err != nil {
			return "", err
		}
		var d struct {
			Dmesg []string `json:"dmesg"`
		}
		_ = json.Unmarshal([]byte(raw), &d)
		return strings.Join(d.Dmesg, "\n"), nil

	case "ls":
		dir := "/"
		if len(parts) > 1 {
			dir = parts[1]
		}
		raw, err := kc.CallSyscall(fmt.Sprintf("SYS_LS %s", dir))
		if err != nil {
			return "", err
		}
		var res struct {
			Success bool     `json:"success"`
			Dir     string   `json:"dir"`
			Entries []string `json:"entries"`
		}
		_ = json.Unmarshal([]byte(raw), &res)
		if len(res.Entries) == 0 {
			return fmt.Sprintf("Directory '%s' is empty or not found.", dir), nil
		}
		return strings.Join(res.Entries, "   "), nil

	case "cat":
		if len(parts) < 2 {
			return "Usage: cat <vfs_path>", nil
		}
		raw, err := kc.CallSyscall(fmt.Sprintf("SYS_CAT %s", parts[1]))
		if err != nil {
			return "", err
		}
		var res struct {
			Success bool   `json:"success"`
			Content string `json:"content"`
			Error   string `json:"error"`
		}
		_ = json.Unmarshal([]byte(raw), &res)
		if !res.Success {
			return res.Error, nil
		}
		return res.Content, nil

	case "spawn":
		if len(parts) < 2 {
			return "Usage: spawn <process_name>", nil
		}
		raw, err := kc.CallSyscall(fmt.Sprintf("SYS_SPAWN %s", parts[1]))
		if err != nil {
			return "", err
		}
		return fmt.Sprintf("Spawned userspace process '%s': %s", parts[1], raw), nil

	case "kill":
		if len(parts) < 2 {
			return "Usage: kill <pid>", nil
		}
		raw, err := kc.CallSyscall(fmt.Sprintf("SYS_KILL %s", parts[1]))
		if err != nil {
			return "", err
		}
		return fmt.Sprintf("SIGKILL sent to PID %s: %s", parts[1], raw), nil

	case "lsmod", "driver-status":
		raw, err := kc.CallSyscall("SYS_DRIVER_STATUS")
		if err != nil {
			return "", err
		}
		var res struct {
			Drivers   []string `json:"drivers"`
			Subsystem string   `json:"subsystem"`
		}
		_ = json.Unmarshal([]byte(raw), &res)
		var sb strings.Builder
		sb.WriteString(fmt.Sprintf("Hardware Subsystem: %s\n", res.Subsystem))
		sb.WriteString("Active Kernel Ring 1 Drivers:\n")
		for _, d := range res.Drivers {
			sb.WriteString(fmt.Sprintf("  • %-26s [Loaded & Verified]\n", d))
		}
		return sb.String(), nil

	case "insmod":
		if len(parts) < 2 {
			return "Usage: insmod <driver_name.carbon>", nil
		}
		raw, err := kc.CallSyscall(fmt.Sprintf("SYS_INSMOD %s", parts[1]))
		if err != nil {
			return "", err
		}
		return fmt.Sprintf("Loaded Google Carbon device driver: %s", raw), nil

	default:
		return fmt.Sprintf("nexus-sh: command not found: %s. Type 'help' for commands.", cmd), nil
	}
}
