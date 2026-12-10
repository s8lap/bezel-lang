module L;

public record Bx<T>(v: T);

// The NESTED component: the field's declared type is a generic record whose
// own type argument is a generic record.
public record Rn<T>(b: Bx<Bx<int>>)
  public method Get(): int
    return 22;
  end Get;
end Rn;
