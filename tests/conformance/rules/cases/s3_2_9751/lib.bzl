module LibP;

public record Tag(n: string);

public class K
  public static method SecondKept(a: Tag, b: Tag): Tag
    var x := a.n.Length;
    return b;
  end SecondKept;

  public static method FirstKept(a: Tag, b: Tag): Tag
    var x := b.n.Length;
    return a;
  end FirstKept;

  public method ISecondKept(k: int, a: Tag, b: Tag): Tag
    var x := a.n.Length + k;
    return b;
  end ISecondKept;

  public method IFirstKept(a: Tag, k: int, b: Tag): Tag
    var x := b.n.Length + k;
    return a;
  end IFirstKept;
end K;
