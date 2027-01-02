package app

import (
	"fmt"
	"os"
	"os/user"
	"path/filepath"
	"regexp"
	"runtime"
	"sort"
	"strings"
	"sync"
	"time"
)

// Log collects what happened, for "Copy details for help". Names of people and computers never get in.
type Log struct {
	mu    sync.Mutex
	lines []string
}

var clean = makeCleaner()

// makeCleaner replaces the home folder, the user name and the computer name.
func makeCleaner() func(string) string {
	var words []string
	home, _ := os.UserHomeDir()
	if u, err := user.Current(); err == nil {
		name := u.Username
		words = append(words, name[strings.LastIndexAny(name, `\/`)+1:], u.Name)
		words = append(words, strings.Fields(u.Name)...)
	}
	if home != "" {
		words = append(words, filepath.Base(home))
	}
	if h, err := os.Hostname(); err == nil {
		words = append(words, h, strings.Split(h, ".")[0])
	}
	return cleaner(home, words)
}

func cleaner(home string, words []string) func(string) string {
	var res []*regexp.Regexp
	sort.Slice(words, func(i, j int) bool { return len(words[i]) > len(words[j]) }) // whole names before their parts
	for _, w := range words {
		if len(w) >= 2 && !strings.EqualFold(w, "root") {
			res = append(res, regexp.MustCompile(`(?i)(^|[^0-9a-z])`+regexp.QuoteMeta(w)+`($|[^0-9a-z])`))
		}
	}
	return func(s string) string {
		if len(home) > 1 {
			s = strings.ReplaceAll(s, home, "~")
		}
		for _, re := range res {
			s = re.ReplaceAllString(s, "${1}***${2}")
		}
		return s
	}
}

// Printf adds a line.
func (l *Log) Printf(format string, a ...any) {
	l.mu.Lock()
	defer l.mu.Unlock()
	if l.lines = append(l.lines, time.Now().Format("15:04:05 ")+clean(fmt.Sprintf(format, a...))); len(l.lines) > 500 {
		l.lines = l.lines[100:]
	}
}

func (l *Log) String() string {
	l.mu.Lock()
	defer l.mu.Unlock()
	return strings.Join(l.lines, "\n") + "\n"
}

func systemName() string { return runtime.GOOS + "/" + runtime.GOARCH + " " + systemVersion() }
