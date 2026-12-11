module Mid;
import LibA;
import LibB;
public class G<T>
  public method SetV(v: T): int
    using var z := new LibB.Box<T>(v);
    return z.Val();
  end SetV;
  public method Gen(v: T): int
    using var z := new LibB.Box<T>(v);
    using var w := new LibA.Box(5);
    return w.Val();
  end Gen;
end G;
