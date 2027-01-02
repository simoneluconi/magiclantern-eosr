package disk

import (
	"bytes"
	"encoding/xml"
	"errors"
	"io"
	"strconv"
	"strings"
)

// parsePlist reads the XML property lists that macOS tools print: dictionaries, arrays, strings, integers and
// booleans; anything else becomes its text. Only used on a Mac, but tested everywhere.
func parsePlist(data []byte) (any, error) {
	d := xml.NewDecoder(bytes.NewReader(data))
	for {
		t, err := d.Token()
		if err != nil {
			return nil, err
		}
		if s, ok := t.(xml.StartElement); ok && s.Name.Local == "plist" {
			v, end, err := plistValue(d)
			if end {
				return nil, errors.New("empty plist")
			}
			return v, err
		}
	}
}

// plistValue reads the next value; end is true if the enclosing element ends instead.
func plistValue(d *xml.Decoder) (v any, end bool, err error) {
	for {
		t, err := d.Token()
		if err == io.EOF {
			err = io.ErrUnexpectedEOF
		}
		if err != nil {
			return nil, false, err
		}
		switch e := t.(type) {
		case xml.EndElement:
			return nil, true, nil
		case xml.StartElement:
			switch e.Name.Local {
			case "dict":
				m := map[string]any{}
				for {
					k, end, err := plistValue(d)
					if err != nil || end {
						return m, false, err
					}
					key, ok := k.(string)
					if !ok {
						return nil, false, errors.New("plist key is not text")
					}
					val, end, err := plistValue(d)
					if err != nil {
						return nil, false, err
					}
					if end {
						return nil, false, errors.New("plist key without a value")
					}
					m[key] = val
				}
			case "array":
				list := []any{}
				for {
					val, end, err := plistValue(d)
					if err != nil || end {
						return list, false, err
					}
					list = append(list, val)
				}
			case "true", "false":
				return e.Name.Local == "true", false, d.Skip()
			default:
				var s string
				if err := d.DecodeElement(&s, &e); err != nil {
					return nil, false, err
				}
				if e.Name.Local == "integer" {
					n, err := strconv.ParseInt(strings.TrimSpace(s), 0, 64)
					return n, false, err
				}
				return s, false, nil
			}
		}
	}
}
