package engine

import (
	"bufio"
	"encoding/json"
	"errors"
	"fmt"
	"io"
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
		return "", fmt.Errorf("cannot connect to the kernel simulation on %s: %w", kc.Addr, err)
	}
	defer conn.Close()

	_ = conn.SetDeadline(time.Now().Add(kc.Timeout))
	fmt.Fprintf(conn, "%s\n", cmd)

	// A Scanner would stop at 64 KB, and dmesg or a file can be longer.
	resp, err := bufio.NewReader(io.LimitReader(conn, maxKernelResponse)).ReadString('\n')
	if err != nil {
		return "", fmt.Errorf("incomplete response from kernel: %w", err)
	}
	return strings.TrimSuffix(resp, "\n"), nil
}

const maxKernelResponse = 16 << 20

// call runs a system call and decodes the answer; a refusal becomes an error.
func (kc *KernelClient) call(cmd string, dst interface{}) error {
	raw, err := kc.CallSyscall(cmd)
	if err != nil {
		return err
	}
	var status struct {
		Error string `json:"error"`
	}
	if err := json.Unmarshal([]byte(raw), &status); err != nil {
		return fmt.Errorf("unreadable response from kernel: %w", err)
	}
	if status.Error != "" {
		return errors.New(status.Error)
	}
	if dst == nil {
		return nil
	}
	return json.Unmarshal([]byte(raw), dst)
}

// ExecuteShellCommand translates shell input into calls to the kernel simulation
func (kc *KernelClient) ExecuteShellCommand(line string) (string, error) {
	trimmed := strings.TrimSpace(line)
	if trimmed == "" {
		return "", nil
	}

	parts := strings.Fields(trimmed)
	cmd := parts[0]

	switch cmd {
	case "help":
		return `NexusOS shell (talks to the kernel simulation)
Available Commands:
  uname             Print the simulated system's identity
  ps, top           List the process table with scheduler state and CPU time
  free              Simulated memory, uptime, ticks and system calls
  dmesg             Kernel log
  ls [dir]          List files in the in-memory file system
  cat [file]        Read a file (e.g. cat /proc/meminfo)
  write [file] [text]  Write one line of text to a file
  rm [file]         Delete a file
  spawn [name]      Add an entry to the process table
  kill [pid]        Mark a process (PID > 4) as a zombie
  reap              Remove zombies
  lsmod             List registered driver names (also: driver-status)
  insmod [driver]   Register a driver name
  clear             Clear virtual terminal screen`, nil

	case "uname":
		var u struct {
			Sysname  string `json:"sysname"`
			Nodename string `json:"nodename"`
			Release  string `json:"release"`
			Version  string `json:"version"`
			Machine  string `json:"machine"`
		}
		if err := kc.call("SYS_UNAME", &u); err != nil {
			return "", err
		}
		return fmt.Sprintf("%s %s %s %s %s", u.Sysname, u.Nodename, u.Release, u.Version, u.Machine), nil

	case "ps", "top":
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
		if err := kc.call("SYS_PS", &pData); err != nil {
			return "", err
		}

		var sb strings.Builder
		sb.WriteString("  PID  PPID  RING                    STATE    MEMORY       CPU     COMMAND\n")
		sb.WriteString("------------------------------------------------------------------\n")
		for _, p := range pData.Processes {
			sb.WriteString(fmt.Sprintf("%5d %5d  %-22s  %-7s  %5d KB  %6.1f s  %s\n",
				p.Pid, p.Ppid, p.Ring, p.State, p.MemoryKb, float64(p.CpuNs)/1e9, p.Name))
		}
		return sb.String(), nil

	case "free":
		var m struct {
			TotalMb      int    `json:"total_mb"`
			UsedMb       int    `json:"used_mb"`
			FreeMb       int    `json:"free_mb"`
			KernelSlabKb int    `json:"kernel_slab_kb"`
			UptimeSec    uint64 `json:"uptime_sec"`
			Ticks        uint64 `json:"ticks"`
			Syscalls     uint64 `json:"syscalls"`
		}
		if err := kc.call("SYS_MEMINFO", &m); err != nil {
			return "", err
		}
		return fmt.Sprintf(
			"             total        used        free   (simulated)\n"+
				"Mem:   %8d MB %8d MB %8d MB\n"+
				"Slab:  %8d KB | Uptime: %d sec | Ticks: %d | Syscalls: %d",
			m.TotalMb, m.UsedMb, m.FreeMb, m.KernelSlabKb, m.UptimeSec, m.Ticks, m.Syscalls,
		), nil

	case "dmesg":
		var d struct {
			Dmesg []string `json:"dmesg"`
		}
		if err := kc.call("SYS_DMESG", &d); err != nil {
			return "", err
		}
		return strings.Join(d.Dmesg, "\n"), nil

	case "ls":
		dir := "/"
		if len(parts) > 1 {
			dir = parts[1]
		}
		var res struct {
			Entries []string `json:"entries"`
		}
		if err := kc.call(fmt.Sprintf("SYS_LS %s", dir), &res); err != nil {
			return "", err
		}
		if len(res.Entries) == 0 {
			return fmt.Sprintf("Directory '%s' is empty or not found.", dir), nil
		}
		return strings.Join(res.Entries, "   "), nil

	case "cat":
		if len(parts) < 2 {
			return "Usage: cat <vfs_path>", nil
		}
		var res struct {
			Content string `json:"content"`
		}
		if err := kc.call(fmt.Sprintf("SYS_CAT %s", parts[1]), &res); err != nil {
			return "", err
		}
		return res.Content, nil

	case "spawn":
		if len(parts) < 2 {
			return "Usage: spawn <process_name>", nil
		}
		var res struct {
			Pid int `json:"pid"`
		}
		if err := kc.call("SYS_SPAWN "+parts[1], &res); err != nil {
			return "", err
		}
		return fmt.Sprintf("Spawned simulated process '%s' with PID %d", parts[1], res.Pid), nil

	case "kill":
		if len(parts) < 2 {
			return "Usage: kill <pid>", nil
		}
		if err := kc.call("SYS_KILL "+parts[1], nil); err != nil {
			return "", err
		}
		return fmt.Sprintf("Process %s killed. It stays a zombie until 'reap'.", parts[1]), nil

	case "reap":
		var res struct {
			Reaped int `json:"reaped"`
		}
		if err := kc.call("SYS_REAP", &res); err != nil {
			return "", err
		}
		return fmt.Sprintf("Removed %d zombie process(es)", res.Reaped), nil

	case "write":
		// The content is everything after the path, with its spaces.
		rest := strings.TrimLeft(strings.TrimPrefix(trimmed, cmd), " \t")
		path, content, found := strings.Cut(rest, " ")
		if !found || strings.ContainsAny(rest, "\r\n") {
			return "Usage: write <vfs_path> <one line of text>", nil
		}
		var res struct {
			Path  string `json:"path"`
			Bytes int    `json:"bytes"`
		}
		if err := kc.call("SYS_WRITE "+path+" "+content, &res); err != nil {
			return "", err
		}
		return fmt.Sprintf("Wrote %d bytes to %s", res.Bytes, res.Path), nil

	case "rm":
		if len(parts) < 2 {
			return "Usage: rm <vfs_path>", nil
		}
		if err := kc.call("SYS_RM "+parts[1], nil); err != nil {
			return "", err
		}
		return "Removed " + parts[1], nil

	case "lsmod", "driver-status":
		var res struct {
			Drivers   []string `json:"drivers"`
			Subsystem string   `json:"subsystem"`
		}
		if err := kc.call("SYS_DRIVER_STATUS", &res); err != nil {
			return "", err
		}
		var sb strings.Builder
		sb.WriteString(fmt.Sprintf("Subsystem: %s\n", res.Subsystem))
		sb.WriteString("Registered drivers:\n")
		for _, d := range res.Drivers {
			sb.WriteString(fmt.Sprintf("  • %-26s [registered]\n", d))
		}
		return sb.String(), nil

	case "insmod":
		if len(parts) < 2 {
			return "Usage: insmod <driver_name.carbon>", nil
		}
		if err := kc.call("SYS_INSMOD "+parts[1], nil); err != nil {
			return "", err
		}
		return fmt.Sprintf("Registered driver name %s (the kernel simulation does not run it)", parts[1]), nil

	default:
		return fmt.Sprintf("nexus-sh: command not found: %s. Type 'help' for commands.", cmd), nil
	}
}
