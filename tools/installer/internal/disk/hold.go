package disk

import "errors"

// ErrChanged: another card is where ours was.
var ErrChanged = errors.New("another card took the place of ours")

// Held is a card that is being worked on. Everything is written by path, and a path says nothing about the card
// behind it: a card taken out and another one put in gets the same letter or the same folder. So before every
// change Still is asked. It is quick, and no card can be changed in the time between its answer and the write.
type Held struct {
	card Card
	look func() error
	done func()
}

// Hold makes sure that the files at c.Mount are those of c, now, and keeps an eye on them until Close. Close it
// before the card is unmounted or ejected.
func Hold(c Card) (*Held, error) {
	h, err := hold(c)
	if err != nil {
		return nil, err
	}
	// only now: whatever is at c.Mount is being watched, so it can't change any more without Still noticing
	now, err := Again(c)
	if err == nil && (now.Mount != c.Mount || now.Device != c.Device) {
		err = ErrChanged
	}
	if err == nil {
		err = h.Still()
	}
	if err != nil {
		h.Close()
		return nil, err
	}
	return h, nil
}

// Still is nil as long as the same card is there.
func (h *Held) Still() error {
	if h.look == nil {
		return ErrNotFound
	}
	return h.look()
}

// Close lets go of the card.
func (h *Held) Close() {
	if h.done != nil {
		h.done()
	}
	h.look, h.done = nil, nil
}
