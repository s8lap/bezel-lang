module L;

public record Bx<T>(v: T);

public record Rw<T>(b: Bx<T>)
  public method Get(): int
    return 7;
  end Get;
end Rw;
