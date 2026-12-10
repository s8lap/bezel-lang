module L;

public record Bx<T>(v: T);

// The CONCRETE component: the field's declared type mentions no type
// parameter, so the instantiation's argument plays no part in it.
public record Rc<T>(b: Bx<int>)
  public method Get(): int
    return 21;
  end Get;
end Rc;
