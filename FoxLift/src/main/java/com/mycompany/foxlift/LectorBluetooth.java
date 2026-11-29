package com.mycompany.foxlift;

import com.fazecast.jSerialComm.SerialPort;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;

public class LectorBluetooth {

    private static final int TIMEOUT_LECTURA_MS = 1000;
    private static final int TIEMPO_ESTABILIZACION_MS = 1500;
    private static final int INTERVALO_CHEQUEO_MS = 250;

    private SerialPort puerto;
    private Thread hiloLectura;
    private volatile boolean conectado;
    private volatile boolean enlaceEstable;
    private volatile boolean cierreSolicitado;

    private Consumer<String> receptorMensajes;
    private Consumer<String> receptorEstado;

    public static List<String> detectarPuertos() {
        List<String> puertos = new ArrayList<>();

        for (SerialPort p : SerialPort.getCommPorts()) {
            puertos.add(
                p.getSystemPortName() + " - " +
                p.getDescriptivePortName()
            );
        }

        return puertos;
    }

    private static String extraerNombrePuerto(String entradaPuerto) {
        if (entradaPuerto == null) {
            return "";
        }
        String limpio = entradaPuerto.trim();
        int separador = limpio.indexOf(" - ");
        if (separador > 0) {
            return limpio.substring(0, separador).trim();
        }
        return limpio;
    }

    public synchronized boolean iniciar(
            String nombrePuerto,
            Consumer<String> receptorMensajes,
            Consumer<String> receptorEstado) {

        this.receptorMensajes = receptorMensajes;
        this.receptorEstado = receptorEstado;

        if (conectado && enlaceEstable) {
            return true;
        }

        detener();

        String puertoLimpio = extraerNombrePuerto(nombrePuerto);
        if (puertoLimpio.isBlank()) {
            notificarEstado("ERROR: Puerto Bluetooth no válido.");
            return false;
        }

        this.cierreSolicitado = false;
        this.enlaceEstable = false;

        SerialPort candidato = SerialPort.getCommPort(puertoLimpio);
        candidato.setComPortParameters(9600, 8, SerialPort.ONE_STOP_BIT, SerialPort.NO_PARITY);
        candidato.setComPortTimeouts(
            SerialPort.TIMEOUT_READ_SEMI_BLOCKING,
            TIMEOUT_LECTURA_MS,
            0
        );

        notificarEstado("CONECTANDO:" + puertoLimpio);

        if (!candidato.openPort()) {
            int codigoError = candidato.getLastErrorCode();
            notificarEstado("ERROR: No se pudo abrir el puerto " + puertoLimpio + " (código " + codigoError + ").");
            return false;
        }

        candidato.flushIOBuffers();

        // Fase 1: verificar que el puerto se mantenga abierto y sin fallos antes de proceder
        long inicio = System.currentTimeMillis();
        while ((System.currentTimeMillis() - inicio) < TIEMPO_ESTABILIZACION_MS) {
            if (cierreSolicitado) {
                if (candidato.isOpen()) {
                    try {
                        candidato.closePort();
                    } catch (Exception ignored) {
                    }
                }
                notificarEstado("DESCONECTADO");
                return false;
            }

            if (!candidato.isOpen() || candidato.getLastErrorCode() != 0) {
                int err = candidato.getLastErrorCode();
                if (candidato.isOpen()) {
                    try {
                        candidato.closePort();
                    } catch (Exception ignored) {
                    }
                }
                notificarEstado("ERROR: Enlace inestable al abrir " + puertoLimpio + " (código " + err + ").");
                return false;
            }

            try {
                Thread.sleep(INTERVALO_CHEQUEO_MS);
            } catch (InterruptedException ie) {
                Thread.currentThread().interrupt();
                if (candidato.isOpen()) {
                    try {
                        candidato.closePort();
                    } catch (Exception ignored) {
                    }
                }
                notificarEstado("DESCONECTADO");
                return false;
            }
        }

        this.puerto = candidato;
        this.conectado = true;
        this.enlaceEstable = true;
        notificarEstado("CONECTADO_ESTABLE:" + candidato.getSystemPortName());

        // Fase 2: bucle continuo de lectura y monitoreo del enlace ya establecido
        hiloLectura = new Thread(() -> {
            String motivoCaida = "";
            StringBuilder bufferLinea = new StringBuilder();
            byte[] bufferLectura = new byte[128];

            try {
                while (conectado && !cierreSolicitado) {
                    SerialPort pActual = this.puerto;
                    if (pActual == null || !pActual.isOpen()) {
                        if (conectado && !cierreSolicitado) {
                            int err = pActual != null ? pActual.getLastErrorCode() : -1;
                            motivoCaida = "Puerto cerrado (código " + err + ").";
                        }
                        break;
                    }

                    int leidos = pActual.readBytes(bufferLectura, bufferLectura.length);

                    if (leidos < 0) {
                        if (conectado && !cierreSolicitado) {
                            motivoCaida = "Error de lectura en el puerto (código " + pActual.getLastErrorCode() + ").";
                        }
                        break;
                    }

                    if (leidos == 0) {
                        continue;
                    }

                    String fragmento = new String(bufferLectura, 0, leidos, StandardCharsets.US_ASCII);

                    for (int i = 0; i < fragmento.length(); i++) {
                        char c = fragmento.charAt(i);
                        if (c == '\n') {
                            String linea = bufferLinea.toString().trim();
                            bufferLinea.setLength(0);
                            if (!linea.isEmpty() && this.receptorMensajes != null) {
                                this.receptorMensajes.accept(linea);
                            }
                        } else if (c != '\r') {
                            bufferLinea.append(c);
                        }
                    }
                }
            } catch (Exception e) {
                if (conectado && !cierreSolicitado) {
                    String detalle = e.getMessage() != null && !e.getMessage().isBlank()
                        ? e.getMessage()
                        : e.getClass().getSimpleName();
                    motivoCaida = detalle;
                }
            } finally {
                boolean caidaInesperada = conectado && !cierreSolicitado;
                conectado = false;
                enlaceEstable = false;

                SerialPort pCerrar = this.puerto;
                this.puerto = null;

                if (pCerrar != null && pCerrar.isOpen()) {
                    try {
                        pCerrar.closePort();
                    } catch (Exception ignored) {
                    }
                }

                if (caidaInesperada) {
                    if (motivoCaida.isBlank()) {
                        motivoCaida = "Enlace perdido.";
                    }
                    notificarEstado("DESCONECTADO_INESPERADO:" + motivoCaida);
                } else {
                    notificarEstado("DESCONECTADO");
                }
            }
        }, "Lector-Bluetooth");

        hiloLectura.setDaemon(true);
        hiloLectura.start();

        return true;
    }

    public synchronized boolean enviar(String comando) {
        if (!estaConectado() || comando == null) {
            return false;
        }

        String limpio = comando.trim();
        if (limpio.isEmpty()) {
            return false;
        }

        byte[] datos = (limpio + "\n").getBytes(StandardCharsets.US_ASCII);
        int enviados = puerto.writeBytes(datos, datos.length);

        return enviados == datos.length;
    }

    public boolean estaConectado() {
        return conectado && enlaceEstable && puerto != null && puerto.isOpen();
    }

    public void detener() {
        SerialPort puertoActual;
        Thread hiloActual;

        synchronized (this) {
            cierreSolicitado = true;
            conectado = false;
            enlaceEstable = false;
            puertoActual = puerto;
            hiloActual = hiloLectura;
            puerto = null;
        }

        if (puertoActual != null && puertoActual.isOpen()) {
            try {
                puertoActual.closePort();
            } catch (Exception ignored) {
            }
        }

        if (hiloActual != null && hiloActual != Thread.currentThread()) {
            try {
                hiloActual.join(500);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        }
    }

    private void notificarEstado(String estado) {
        if (receptorEstado != null) {
            receptorEstado.accept(estado);
        }
    }
}