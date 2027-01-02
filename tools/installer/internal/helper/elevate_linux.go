package helper

import (
	"bytes"
	"context"
	"errors"
	"fmt"
	"os/exec"
	"strings"
)

const firstAsk = false

// set by the test build only
var pkexec = "pkexec"

func elevated(ctx context.Context, self string, args []string) error {
	path, err := exec.LookPath(pkexec)
	if err != nil {
		return errNoPrompt
	}
	cmd := exec.CommandContext(ctx, path, append([]string{"--disable-internal-agent", self}, args...)...)
	var stderr bytes.Buffer
	cmd.Stderr = &stderr
	err = cmd.Run()
	var exit *exec.ExitError
	if errors.As(err, &exit) {
		switch exit.ExitCode() {
		case 126:
			if strings.Contains(stderr.String(), "dismissed") {
				return errDeclined
			}
			return errNoPrompt // not allowed this way; the terminal may still work
		case 127:
			return errNoPrompt // nobody to ask the password
		}
		return fmt.Errorf("the helper ended with code %d", exit.ExitCode())
	}
	return err
}
