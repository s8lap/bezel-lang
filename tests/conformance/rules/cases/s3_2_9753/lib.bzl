module LibO2;

public record Tag(n: string);

public record Other(m: string);

public class O
  public static method M(a: Tag): Tag => a;

  public static method M(a: Tag, k: int): int => a.n.Length + k;

  public static method M(a: Other): int => a.m.Length;

  public static method M(k: int, a: Tag): Tag => a;
end O;
