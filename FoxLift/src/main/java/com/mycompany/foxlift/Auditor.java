package com.mycompany.foxlift;

/**
 * Auditor independiente encargado de consultar
 * periódicamente el estado persistente de Orquita.
 */
public class Auditor implements Runnable {

    private static final int REGISTROS_ESCAPE = 3;
    private static final long INTERVALO_AUDITORIA_MS = 2000;

    private final RegistroObjeto registro;
    private final InterfazServidor interfaz;

    private Thread hiloAuditor;
    private volatile boolean ejecutando;
    private volatile boolean escapeInformado;
    private int ultimaCantidadLogueada = -1;

    public Auditor(InterfazServidor interfaz) {
        if (interfaz == null) {
            throw new IllegalArgumentException("La interfaz no puede ser nula.");
        }
        this.interfaz = interfaz;
        this.registro = new RegistroObjeto();
        this.ejecutando = false;
        this.escapeInformado = false;
    }

    public void iniciar() {
        if (ejecutando) {
            return;
        }

        ejecutando = true;
        hiloAuditor = new Thread(this, "Auditor-Orquita");
        hiloAuditor.setDaemon(true);
        hiloAuditor.start();

        interfaz.agregarLog("Auditor iniciado.");
        interfaz.agregarLog("El Auditor consultará estomago.txt periódicamente.");
    }

    @Override
    public void run() {
        while (ejecutando) {
            try {
                int cantidad = registro.contarRegistros();

                if (cantidad != ultimaCantidadLogueada) {
                    ultimaCantidadLogueada = cantidad;
                    interfaz.agregarLog("Auditor: " + cantidad + " registros válidos encontrados.");
                }

                if (cantidad >= REGISTROS_ESCAPE && !escapeInformado) {
                    escapeInformado = true;
                    interfaz.modoEscape();
                } else if (cantidad < REGISTROS_ESCAPE && escapeInformado) {
                    escapeInformado = false;
                }

                Thread.sleep(INTERVALO_AUDITORIA_MS);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                ejecutando = false;
            } catch (Exception e) {
                if (ejecutando) {
                    interfaz.agregarLog("Error del Auditor: " + e.getMessage());
                }
            }
        }
    }

    public void detener() {
        ejecutando = false;
        if (hiloAuditor != null && hiloAuditor.isAlive()) {
            hiloAuditor.interrupt();
        }
    }
}