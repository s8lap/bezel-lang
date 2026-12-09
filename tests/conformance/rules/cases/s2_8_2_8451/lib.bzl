module L;
public class Helper
  public static method Bump(x: int): int
    return x + 1;
  end Bump;
end Helper;
public class G<T>
  public method Run(): int
    return Helper.Bump(41);
  end Run;
  public method Take(v: T): int
    return Helper.Bump(1);
  end Take;
end G;
