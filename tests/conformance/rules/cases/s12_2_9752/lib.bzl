module LibH;

public record Tag(n: string);

public class KRo
  public method Keep(a: Tag): Tag => new Tag("ro");
end KRo;
