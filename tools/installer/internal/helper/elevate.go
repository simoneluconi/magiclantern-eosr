package helper

import (
	"context"
	"errors"
	"os"
	"strings"
	"time"
)

// Hooks tell the page what the system is about to do.
type Hooks struct {
	Asking func()               // the system's own permission window comes now
	Manual func(command string) // no permission window here: this command does it, in a terminal
	Here   func() bool          // is the card still there? Asked while waiting for the user
}

var (
	errDeclined = errors.New("declined")
	errNoPrompt = errors.New("this system has no permission window")
)

// Do runs the request, asking for administrator rights only if it can't be done without.
func Do(ctx context.Context, q Request, h Hooks) Result {
	q.Owner = os.Getuid()
	q.own = true
	if firstAsk && h.Asking != nil {
		h.Asking()
	}
	r := Run(q)
	if r.Code != Denied {
		return r
	}
	os.Remove(q.Dir + string(os.PathSeparator) + q.Name + ".bin") // from the attempt that wrote nothing
	self, err := os.Executable()
	if err != nil {
		return Result{Code: Denied, Detail: err.Error()}
	}
	if h.Asking != nil {
		h.Asking()
	}
	err = elevated(ctx, self, q.Args())
	if got, ok := readResult(q); ok {
		return got
	}
	switch {
	case errors.Is(err, errDeclined):
		return Result{Code: Declined}
	case errors.Is(err, errNoPrompt) && h.Manual != nil:
		h.Manual("sudo " + shellLine(append([]string{self}, q.Args()...)))
		return wait(ctx, q, 15*time.Minute, h.Here)
	case err != nil:
		return Result{Code: Denied, Detail: err.Error()}
	}
	return wait(ctx, q, 5*time.Second, nil)
}

func wait(ctx context.Context, q Request, limit time.Duration, here func() bool) Result {
	end := time.Now().Add(limit)
	for n, missed := 1, 0; time.Now().Before(end) && ctx.Err() == nil; n++ {
		if r, ok := readResult(q); ok {
			return r
		}
		if here != nil && n%5 == 0 {
			if missed++; here() {
				missed = 0
			}
			if missed == 3 {
				return Result{Code: NotFound, Detail: "taken out while waiting"}
			}
		}
		time.Sleep(300 * time.Millisecond)
	}
	return Result{Code: Declined, Detail: "no answer from the helper"}
}

// shellLine quotes a command for a POSIX shell.
func shellLine(args []string) string {
	out := make([]string, len(args))
	for i, a := range args {
		if a != "" && strings.Trim(a, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/._-,:") == "" {
			out[i] = a
		} else {
			out[i] = "'" + strings.ReplaceAll(a, "'", `'\''`) + "'"
		}
	}
	return strings.Join(out, " ")
}
