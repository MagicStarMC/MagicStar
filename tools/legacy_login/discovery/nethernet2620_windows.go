//go:build nethernet2620

package discovery

import (
	"context"
	"github.com/df-mc/go-nethernet"
)

func OperatorIssuer(path string) (func(context.Context) (*nethernet.Identity, error), error) {
	op, err := loadOperatorIdentity(path)
	if err != nil {
		return nil, err
	}
	return func(context.Context) (*nethernet.Identity, error) { return nethernet.ServerIdentity(op.key, "self") }, nil
}
