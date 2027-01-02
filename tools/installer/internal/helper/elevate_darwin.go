package helper

import (
	"bytes"
	"context"
	"errors"
	"os/exec"
	"strings"
)

// Run already asks for the password, through authopen (see disk.OpenRaw)
const firstAsk = true

// elevated is the second way, for systems where authopen isn't allowed to hand over the card.
func elevated(ctx context.Context, self string, args []string) error {
	line := shellLine(append([]string{self}, args...))
	quoted := strings.NewReplacer(`\`, `\\`, `"`, `\"`).Replace(line)
	cmd := exec.CommandContext(ctx, "/usr/bin/osascript", "-e",
		`do shell script "`+quoted+`" with prompt "The Magic Lantern card installer needs to prepare your card." with administrator privileges`)
	var stderr bytes.Buffer
	cmd.Stderr = &stderr
	err := cmd.Run()
	if err != nil && strings.Contains(stderr.String(), "-128") {
		return errDeclined // "User canceled"
	}
	var exit *exec.ExitError
	if errors.As(err, &exit) {
		return errors.New("the helper could not work")
	}
	return err
}
